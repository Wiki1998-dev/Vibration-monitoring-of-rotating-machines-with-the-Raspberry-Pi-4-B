// SPDX-License-Identifier: GPL-2.0-only
/*
 * ST IIS3DWB vibration sensor: 3 axes, 26.7 kHz, SPI
 *
 * The sensor collects 512 samples (19 ms) in its own memory and raises an
 * interrupt when the watermark is reached. The thread of the interrupt empties
 * the memory in one burst. The interrupt marks the time of a known sample, from
 * which the time of every sample is reconstructed.
 *
 * Datasheet: https://www.st.com/resource/en/datasheet/iis3dwb.pdf
 */

#include <linux/bitfield.h>
#include <linux/bits.h>
#include <linux/cleanup.h>
#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/seq_file.h>
#include <linux/spi/spi.h>
#include <linux/unaligned.h>

#include <linux/iio/buffer.h>
#include <linux/iio/iio.h>
#include <linux/iio/kfifo_buf.h>
#include <linux/iio/sysfs.h>

#include "sample_clock.h"

#define IIS3DWB_FIFO_CTRL1		0x07
#define IIS3DWB_FIFO_CTRL2		0x08
#define IIS3DWB_FIFO_CTRL3		0x09
#define   IIS3DWB_BATCH_ACCEL		0x0a
#define IIS3DWB_FIFO_CTRL4		0x0a
#define   IIS3DWB_FIFO_BYPASS		0x00	/* also empties the memory */
#define   IIS3DWB_FIFO_CONTINUOUS	0x06
#define IIS3DWB_INT1_CTRL		0x0d
#define   IIS3DWB_INT1_FIFO_TH		BIT(3)
#define IIS3DWB_WHO_AM_I		0x0f
#define   IIS3DWB_ID			0x7b
#define IIS3DWB_CTRL1_XL		0x10
#define   IIS3DWB_XL_ENABLE		0xa0
#define   IIS3DWB_XL_RANGE		GENMASK(3, 2)
#define IIS3DWB_CTRL3_C			0x12
#define   IIS3DWB_SW_RESET		BIT(0)
#define   IIS3DWB_IF_INC		BIT(2)	/* registers advance in a burst */
#define   IIS3DWB_BDU			BIT(6)	/* both bytes belong together */
#define IIS3DWB_CTRL4_C			0x13
#define   IIS3DWB_I2C_DISABLE		BIT(2)
#define IIS3DWB_STATUS			0x1e
#define   IIS3DWB_XL_READY		BIT(0)
#define IIS3DWB_OUT_TEMP		0x20
#define IIS3DWB_OUT_ACCEL		0x28
#define IIS3DWB_FIFO_STATUS1		0x3a
#define   IIS3DWB_FIFO_LEVEL		GENMASK(9, 0)
#define   IIS3DWB_FIFO_OVERRUN		(BIT(14) | BIT(11))	/* now, or latched */
#define IIS3DWB_FREQ_FINE		0x63	/* deviation in steps of 0.15 % */
#define IIS3DWB_FIFO_DATA		0x78
#define   IIS3DWB_TAG_SENSOR		GENMASK(7, 3)
#define   IIS3DWB_TAG_ACCEL		0x02
#define IIS3DWB_MAX_REGISTER		0x7e
#define IIS3DWB_READ			BIT(7)

#define IIS3DWB_RATE_HZ			26667
#define IIS3DWB_FIFO_SIZE		512	/* samples */
#define IIS3DWB_FIFO_WORD		7	/* tag and three axes */
#define IIS3DWB_AXES			3

/*
 * 128 samples take 4.8 ms. That makes 208 interrupts per second and leaves
 * 14.4 ms until samples are lost.
 */
#define IIS3DWB_WATERMARK_MIN		32
#define IIS3DWB_WATERMARK_MAX		128

#define IIS3DWB_BOOT_US			(10 * USEC_PER_MSEC)
#define IIS3DWB_SETTLE_US		(12 * USEC_PER_MSEC)	/* turn-on time: 10 ms */
#define IIS3DWB_RESET_TIMEOUT_US	(20 * USEC_PER_MSEC)

struct iis3dwb {
	struct spi_device *spi;
	struct regmap *regmap;

	/* Protects the configuration of the sensor and all members below. */
	struct mutex lock;
	unsigned int range;	/* index into iis3dwb_ranges */
	unsigned int watermark;
	u32 rate_mhz;

	u32 next_index;		/* running number of the samples */
	struct sample_clock clock;
	u64 samples;
	u64 overruns;
	u64 errors;

	s64 irq_time;		/* written while the thread cannot run */

	IIO_DECLARE_BUFFER_WITH_TS(__le16, scan, IIS3DWB_AXES);

	/* The controller moves these two by DMA: nothing else in their lines. */
	u8 command __aligned(IIO_DMA_MINALIGN);
	u8 fifo[IIS3DWB_FIFO_SIZE * IIS3DWB_FIFO_WORD] __aligned(IIO_DMA_MINALIGN);
};

struct iis3dwb_range {
	u8 bits;		/* not in ascending order */
	int scale[2];		/* m/s^2 per digit, IIO_VAL_INT_PLUS_NANO */
};

/* 0.061, 0.122, 0.244 and 0.488 mg per digit */
static const struct iis3dwb_range iis3dwb_ranges[] = {
	{ .bits = 0, .scale = { 0, 598206 } },		/* 2 g */
	{ .bits = 2, .scale = { 0, 1196411 } },		/* 4 g */
	{ .bits = 3, .scale = { 0, 2392823 } },		/* 8 g */
	{ .bits = 1, .scale = { 0, 4785645 } },		/* 16 g */
};

static const int iis3dwb_scale_available[] = {
	0, 598206, 0, 1196411, 0, 2392823, 0, 4785645,
};

static const struct regmap_config iis3dwb_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,
	.max_register = IIS3DWB_MAX_REGISTER,
	.read_flag_mask = IIS3DWB_READ,
};

/* Sensor */

/*
 * Brings the sensor into a known state. This happens before every use and not
 * only once, because a sensor that has lost its supply for a moment has
 * forgotten its settings.
 */
static int iis3dwb_reset(struct iis3dwb *st)
{
	unsigned int value;
	int ret;

	ret = regmap_read(st->regmap, IIS3DWB_WHO_AM_I, &value);
	if (ret)
		return ret;
	if (value != IIS3DWB_ID) {
		dev_err(&st->spi->dev, "no IIS3DWB: identity %#04x\n", value);
		return -ENXIO;
	}

	ret = regmap_write(st->regmap, IIS3DWB_CTRL3_C, IIS3DWB_SW_RESET);
	if (ret)
		return ret;
	fsleep(100);
	ret = regmap_read_poll_timeout(st->regmap, IIS3DWB_CTRL3_C, value,
				       !(value & IIS3DWB_SW_RESET), 500,
				       IIS3DWB_RESET_TIMEOUT_US);
	if (ret)
		return ret;

	ret = regmap_write(st->regmap, IIS3DWB_CTRL3_C, IIS3DWB_BDU | IIS3DWB_IF_INC);
	if (ret)
		return ret;
	ret = regmap_write(st->regmap, IIS3DWB_CTRL4_C, IIS3DWB_I2C_DISABLE);
	if (ret)
		return ret;

	/* The factory has measured how far the rate of this sensor is off. */
	ret = regmap_read(st->regmap, IIS3DWB_FREQ_FINE, &value);
	if (ret)
		return ret;
	st->rate_mhz = IIS3DWB_RATE_HZ * 1000 + IIS3DWB_RATE_HZ * 15 * (s8)value / 10;

	return 0;
}

static int iis3dwb_power_on(struct iis3dwb *st)
{
	int ret;

	ret = iis3dwb_reset(st);
	if (ret)
		return ret;
	ret = regmap_write(st->regmap, IIS3DWB_CTRL1_XL, IIS3DWB_XL_ENABLE |
			   FIELD_PREP(IIS3DWB_XL_RANGE, iis3dwb_ranges[st->range].bits));
	if (ret)
		return ret;
	fsleep(IIS3DWB_SETTLE_US);

	return 0;
}

static int iis3dwb_power_off(struct iis3dwb *st)
{
	return regmap_write(st->regmap, IIS3DWB_CTRL1_XL, 0);
}

static int iis3dwb_fifo_restart(struct iis3dwb *st)
{
	int ret;

	ret = regmap_write(st->regmap, IIS3DWB_FIFO_CTRL4, IIS3DWB_FIFO_BYPASS);
	if (ret)
		return ret;

	return regmap_write(st->regmap, IIS3DWB_FIFO_CTRL4, IIS3DWB_FIFO_CONTINUOUS);
}

/*
 * Fill level, or an error: -EPROTO if the answer makes no sense, -EOVERFLOW if
 * samples have been lost since the last call.
 */
static int iis3dwb_fifo_level(struct iis3dwb *st)
{
	unsigned int status, level;
	__le16 raw;
	int ret;

	ret = regmap_bulk_read(st->regmap, IIS3DWB_FIFO_STATUS1, &raw, sizeof(raw));
	if (ret)
		return ret;
	status = le16_to_cpu(raw);

	/* A loose wire reads as 0xffff here, which is no overrun. */
	level = FIELD_GET(IIS3DWB_FIFO_LEVEL, status);
	if (level > IIS3DWB_FIFO_SIZE)
		return -EPROTO;
	if (status & IIS3DWB_FIFO_OVERRUN)
		return -EOVERFLOW;

	return level;
}

/* The address of the memory wraps around, so one burst can read all words. */
static int iis3dwb_fifo_read(struct iis3dwb *st, unsigned int words)
{
	struct spi_transfer transfers[] = {
		{
			.tx_buf = &st->command,
			.len = sizeof(st->command),
		}, {
			.rx_buf = st->fifo,
			.len = words * IIS3DWB_FIFO_WORD,
		},
	};
	int ret;

	st->command = IIS3DWB_FIFO_DATA | IIS3DWB_READ;
	ret = spi_sync_transfer(st->spi, transfers, ARRAY_SIZE(transfers));
	if (ret)
		return ret;

	/* A loose wire reads as 0x00 or 0xff. */
	for (unsigned int i = 0; i < words; i++) {
		if (FIELD_GET(IIS3DWB_TAG_SENSOR, st->fifo[i * IIS3DWB_FIFO_WORD]) !=
		    IIS3DWB_TAG_ACCEL)
			return -EPROTO;
	}

	return 0;
}

/* Data */

static void iis3dwb_push(struct iio_dev *indio_dev, unsigned int first,
			 unsigned int count)
{
	struct iis3dwb *st = iio_priv(indio_dev);

	for (unsigned int i = first; i < first + count; i++) {
		/* The axes follow the tag. */
		memcpy(st->scan, &st->fifo[i * IIS3DWB_FIFO_WORD + 1],
		       IIS3DWB_AXES * sizeof(__le16));
		iio_push_to_buffers_with_ts(indio_dev, st->scan, sizeof(st->scan),
					    sample_clock_time(&st->clock, st->next_index));
		st->next_index++;
	}
	st->samples += count;
}

/*
 * After an overrun nobody knows how many samples are missing. The caller then
 * discards the rest as well. This makes the gap 19 ms long at least, so that it
 * cannot be overlooked in the time stamps.
 */
static int iis3dwb_drain(struct iio_dev *indio_dev)
{
	struct iis3dwb *st = iio_priv(indio_dev);
	int level, ret;

	level = iis3dwb_fifo_level(st);
	if (level < 0)
		return level;
	if (level < st->watermark)
		return -EPROTO;

	ret = iis3dwb_fifo_read(st, level);
	if (ret)
		return ret;

	/* Something may have held us up between the level and the data. */
	ret = iis3dwb_fifo_level(st);
	if (ret < 0)
		return ret;

	/*
	 * The interrupt came with the sample that reached the watermark. More
	 * may have arrived until the memory was read.
	 */
	sample_clock_begin(&st->clock, st->next_index, st->watermark, st->irq_time);
	iis3dwb_push(indio_dev, 0, st->watermark);
	sample_clock_end(&st->clock, st->next_index - 1, st->irq_time);
	iis3dwb_push(indio_dev, st->watermark, level - st->watermark);

	return 0;
}

static irqreturn_t iis3dwb_irq(int irq, void *data)
{
	struct iio_dev *indio_dev = data;
	struct iis3dwb *st = iio_priv(indio_dev);

	st->irq_time = iio_get_time_ns(indio_dev);

	return IRQ_WAKE_THREAD;
}

static irqreturn_t iis3dwb_irq_thread(int irq, void *data)
{
	struct iio_dev *indio_dev = data;
	struct iis3dwb *st = iio_priv(indio_dev);
	int ret;

	guard(mutex)(&st->lock);

	ret = iis3dwb_drain(indio_dev);
	if (!ret)
		return IRQ_HANDLED;

	if (ret == -EOVERFLOW) {
		st->overruns++;
		dev_warn_ratelimited(&st->spi->dev, "samples lost, system too busy\n");
	} else {
		st->errors++;
		dev_warn_ratelimited(&st->spi->dev, "cannot read samples: %d\n", ret);
		/* The line may stay active: do not let it occupy a processor. */
		fsleep(10 * USEC_PER_MSEC);
	}
	sample_clock_restart(&st->clock, st->next_index - 1);
	iis3dwb_fifo_restart(st);

	return IRQ_HANDLED;
}

static int iis3dwb_start(struct iis3dwb *st)
{
	int ret;

	ret = iis3dwb_power_on(st);
	if (ret)
		return ret;
	ret = regmap_write(st->regmap, IIS3DWB_FIFO_CTRL1, st->watermark);
	if (ret)
		return ret;
	ret = regmap_write(st->regmap, IIS3DWB_FIFO_CTRL2, 0);
	if (ret)
		return ret;
	ret = regmap_write(st->regmap, IIS3DWB_FIFO_CTRL3, IIS3DWB_BATCH_ACCEL);
	if (ret)
		return ret;
	ret = regmap_write(st->regmap, IIS3DWB_INT1_CTRL, IIS3DWB_INT1_FIFO_TH);
	if (ret)
		return ret;

	st->next_index = 0;
	sample_clock_init(&st->clock, st->rate_mhz);

	return iis3dwb_fifo_restart(st);
}

static int iis3dwb_buffer_postenable(struct iio_dev *indio_dev)
{
	struct iis3dwb *st = iio_priv(indio_dev);
	int ret;

	scoped_guard(mutex, &st->lock) {
		ret = iis3dwb_start(st);
		if (ret) {
			iis3dwb_power_off(st);
			return ret;
		}
	}
	enable_irq(st->spi->irq);

	return 0;
}

static int iis3dwb_buffer_predisable(struct iio_dev *indio_dev)
{
	struct iis3dwb *st = iio_priv(indio_dev);

	/* Waits for the thread, which takes the lock. */
	disable_irq(st->spi->irq);

	guard(mutex)(&st->lock);

	return iis3dwb_power_off(st);
}

static const struct iio_buffer_setup_ops iis3dwb_buffer_ops = {
	.postenable = iis3dwb_buffer_postenable,
	.predisable = iis3dwb_buffer_predisable,
};

/* IIO interface */

static int iis3dwb_read_temperature(struct iis3dwb *st, int *val)
{
	__le16 raw;
	int ret;

	ret = regmap_bulk_read(st->regmap, IIS3DWB_OUT_TEMP, &raw, sizeof(raw));
	if (ret)
		return ret;
	*val = (s16)le16_to_cpu(raw);

	return 0;
}

static int iis3dwb_read_accel(struct iis3dwb *st, int axis, int *val)
{
	__le16 raw[IIS3DWB_AXES];
	unsigned int status;
	int ret;

	ret = regmap_read_poll_timeout(st->regmap, IIS3DWB_STATUS, status,
				       status & IIS3DWB_XL_READY, 100,
				       IIS3DWB_SETTLE_US);
	if (ret)
		return ret;
	ret = regmap_bulk_read(st->regmap, IIS3DWB_OUT_ACCEL, raw, sizeof(raw));
	if (ret)
		return ret;
	*val = (s16)le16_to_cpu(raw[axis]);

	return 0;
}

/* The sensor is off between two measurements. */
static int iis3dwb_measure(struct iis3dwb *st, const struct iio_chan_spec *chan,
			   int *val)
{
	int ret, off;

	guard(mutex)(&st->lock);

	ret = iis3dwb_power_on(st);
	if (!ret && chan->type == IIO_TEMP)
		ret = iis3dwb_read_temperature(st, val);
	else if (!ret)
		ret = iis3dwb_read_accel(st, chan->scan_index, val);
	off = iis3dwb_power_off(st);

	return ret ?: off;
}

static int iis3dwb_read_raw(struct iio_dev *indio_dev,
			    const struct iio_chan_spec *chan,
			    int *val, int *val2, long mask)
{
	struct iis3dwb *st = iio_priv(indio_dev);
	u32 rate;
	int ret;

	switch (mask) {
	case IIO_CHAN_INFO_RAW:
		if (iio_device_claim_direct(indio_dev)) {
			ret = iis3dwb_measure(st, chan, val);
			iio_device_release_direct(indio_dev);
		} else if (chan->type == IIO_TEMP) {
			ret = iis3dwb_read_temperature(st, val);
		} else {
			ret = -EBUSY;
		}
		return ret ?: IIO_VAL_INT;
	case IIO_CHAN_INFO_SCALE:
		if (chan->type == IIO_TEMP) {
			*val = 1000;		/* millidegrees */
			*val2 = 256;
			return IIO_VAL_FRACTIONAL;
		}
		*val = iis3dwb_ranges[READ_ONCE(st->range)].scale[0];
		*val2 = iis3dwb_ranges[READ_ONCE(st->range)].scale[1];
		return IIO_VAL_INT_PLUS_NANO;
	case IIO_CHAN_INFO_OFFSET:
		*val = 25 * 256;
		return IIO_VAL_INT;
	case IIO_CHAN_INFO_SAMP_FREQ:
		rate = READ_ONCE(st->rate_mhz);
		*val = rate / 1000;
		*val2 = (rate % 1000) * 1000;
		return IIO_VAL_INT_PLUS_MICRO;
	default:
		return -EINVAL;
	}
}

static int iis3dwb_read_avail(struct iio_dev *indio_dev,
			      const struct iio_chan_spec *chan,
			      const int **vals, int *type, int *length, long mask)
{
	switch (mask) {
	case IIO_CHAN_INFO_SCALE:
		*vals = iis3dwb_scale_available;
		*type = IIO_VAL_INT_PLUS_NANO;
		*length = ARRAY_SIZE(iis3dwb_scale_available);
		return IIO_AVAIL_LIST;
	default:
		return -EINVAL;
	}
}

static int iis3dwb_write_raw(struct iio_dev *indio_dev,
			     const struct iio_chan_spec *chan,
			     int val, int val2, long mask)
{
	struct iis3dwb *st = iio_priv(indio_dev);
	unsigned int i;

	if (mask != IIO_CHAN_INFO_SCALE)
		return -EINVAL;

	for (i = 0; i < ARRAY_SIZE(iis3dwb_ranges); i++) {
		if (val == iis3dwb_ranges[i].scale[0] && val2 == iis3dwb_ranges[i].scale[1])
			break;
	}
	if (i == ARRAY_SIZE(iis3dwb_ranges))
		return -EINVAL;

	/* A change in the middle of a stream would spoil the data. */
	if (!iio_device_claim_direct(indio_dev))
		return -EBUSY;
	scoped_guard(mutex, &st->lock)
		WRITE_ONCE(st->range, i);	/* written when it is switched on */
	iio_device_release_direct(indio_dev);

	return 0;
}

static int iis3dwb_write_raw_get_fmt(struct iio_dev *indio_dev,
				     const struct iio_chan_spec *chan, long mask)
{
	return IIO_VAL_INT_PLUS_NANO;
}

/* Called while the buffer is still off. */
static int iis3dwb_set_watermark(struct iio_dev *indio_dev, unsigned int watermark)
{
	struct iis3dwb *st = iio_priv(indio_dev);

	guard(mutex)(&st->lock);
	st->watermark = clamp(watermark, IIS3DWB_WATERMARK_MIN, IIS3DWB_WATERMARK_MAX);

	return 0;
}

static int iis3dwb_reg_access(struct iio_dev *indio_dev, unsigned int reg,
			      unsigned int writeval, unsigned int *readval)
{
	struct iis3dwb *st = iio_priv(indio_dev);

	if (readval)
		return regmap_read(st->regmap, reg, readval);

	return regmap_write(st->regmap, reg, writeval);
}

static const struct iio_info iis3dwb_info = {
	.read_raw = iis3dwb_read_raw,
	.read_avail = iis3dwb_read_avail,
	.write_raw = iis3dwb_write_raw,
	.write_raw_get_fmt = iis3dwb_write_raw_get_fmt,
	.hwfifo_set_watermark = iis3dwb_set_watermark,
	.debugfs_reg_access = iis3dwb_reg_access,
};

static ssize_t hwfifo_watermark_show(struct device *dev, struct device_attribute *attr,
				     char *buf)
{
	struct iis3dwb *st = iio_priv(dev_to_iio_dev(dev));

	return sysfs_emit(buf, "%u\n", READ_ONCE(st->watermark));
}

static ssize_t hwfifo_enabled_show(struct device *dev, struct device_attribute *attr,
				   char *buf)
{
	return sysfs_emit(buf, "1\n");	/* there is no other way at this rate */
}

IIO_STATIC_CONST_DEVICE_ATTR(hwfifo_watermark_min, __stringify(IIS3DWB_WATERMARK_MIN));
IIO_STATIC_CONST_DEVICE_ATTR(hwfifo_watermark_max, __stringify(IIS3DWB_WATERMARK_MAX));
static IIO_DEVICE_ATTR_RO(hwfifo_watermark, 0);
static IIO_DEVICE_ATTR_RO(hwfifo_enabled, 0);

static const struct iio_dev_attr *iis3dwb_fifo_attributes[] = {
	&iio_dev_attr_hwfifo_watermark_min,
	&iio_dev_attr_hwfifo_watermark_max,
	&iio_dev_attr_hwfifo_watermark,
	&iio_dev_attr_hwfifo_enabled,
	NULL
};

#define IIS3DWB_ACCEL_CHANNEL(_axis, _index) {				\
	.type = IIO_ACCEL,						\
	.modified = 1,							\
	.channel2 = IIO_MOD_##_axis,					\
	.info_mask_separate = BIT(IIO_CHAN_INFO_RAW),			\
	.info_mask_shared_by_type = BIT(IIO_CHAN_INFO_SCALE),		\
	.info_mask_shared_by_type_available = BIT(IIO_CHAN_INFO_SCALE),	\
	.info_mask_shared_by_all = BIT(IIO_CHAN_INFO_SAMP_FREQ),	\
	.scan_index = _index,						\
	.scan_type = {							\
		.sign = 's',						\
		.realbits = 16,						\
		.storagebits = 16,					\
		.endianness = IIO_LE,					\
	},								\
}

static const struct iio_chan_spec iis3dwb_channels[] = {
	IIS3DWB_ACCEL_CHANNEL(X, 0),
	IIS3DWB_ACCEL_CHANNEL(Y, 1),
	IIS3DWB_ACCEL_CHANNEL(Z, 2),
	{
		.type = IIO_TEMP,
		.info_mask_separate = BIT(IIO_CHAN_INFO_RAW) |
				      BIT(IIO_CHAN_INFO_SCALE) |
				      BIT(IIO_CHAN_INFO_OFFSET),
		.scan_index = -1,
	},
	IIO_CHAN_SOFT_TIMESTAMP(3),
};

/* The sensor always delivers all axes; the core picks what was enabled. */
static const unsigned long iis3dwb_scan_masks[] = { GENMASK(2, 0), 0 };

static int iis3dwb_statistics_show(struct seq_file *s, void *unused)
{
	struct iis3dwb *st = s->private;

	guard(mutex)(&st->lock);
	seq_printf(s, "samples   %llu\noverruns  %llu\nerrors    %llu\n",
		   st->samples, st->overruns, st->errors);
	seq_printf(s, "period_ns %lld\n", st->clock.period_fp >> SAMPLE_CLOCK_SHIFT);

	return 0;
}
DEFINE_SHOW_ATTRIBUTE(iis3dwb_statistics);

static int iis3dwb_probe(struct spi_device *spi)
{
	static const char * const supplies[] = { "vdd", "vddio" };
	struct device *dev = &spi->dev;
	struct iio_dev *indio_dev;
	struct iis3dwb *st;
	int ret;

	indio_dev = devm_iio_device_alloc(dev, sizeof(*st));
	if (!indio_dev)
		return -ENOMEM;

	st = iio_priv(indio_dev);
	st->spi = spi;
	st->range = ARRAY_SIZE(iis3dwb_ranges) - 1;
	st->watermark = IIS3DWB_WATERMARK_MAX;
	ret = devm_mutex_init(dev, &st->lock);
	if (ret)
		return ret;

	st->regmap = devm_regmap_init_spi(spi, &iis3dwb_regmap_config);
	if (IS_ERR(st->regmap))
		return dev_err_probe(dev, PTR_ERR(st->regmap), "cannot set up the registers\n");

	ret = devm_regulator_bulk_get_enable(dev, ARRAY_SIZE(supplies), supplies);
	if (ret)
		return dev_err_probe(dev, ret, "cannot switch the supply on\n");
	fsleep(IIS3DWB_BOOT_US);

	ret = iis3dwb_reset(st);
	if (ret)
		return dev_err_probe(dev, ret, "sensor does not respond\n");

	/*
	 * With an edge the driver would wait forever if the watermark was
	 * reached again before the thread was done.
	 */
	if (spi->irq <= 0 || irq_get_trigger_type(spi->irq) != IRQ_TYPE_LEVEL_HIGH)
		return dev_err_probe(dev, -EINVAL, "INT1 needs an active high level interrupt\n");

	indio_dev->name = "iis3dwb";
	indio_dev->info = &iis3dwb_info;
	indio_dev->channels = iis3dwb_channels;
	indio_dev->num_channels = ARRAY_SIZE(iis3dwb_channels);
	indio_dev->available_scan_masks = iis3dwb_scan_masks;
	indio_dev->modes = INDIO_DIRECT_MODE;

	ret = devm_iio_kfifo_buffer_setup_ext(dev, indio_dev, &iis3dwb_buffer_ops,
					      iis3dwb_fifo_attributes);
	if (ret)
		return ret;

	ret = devm_request_threaded_irq(dev, spi->irq, iis3dwb_irq, iis3dwb_irq_thread,
					IRQF_ONESHOT | IRQF_NO_AUTOEN, "iis3dwb", indio_dev);
	if (ret)
		return dev_err_probe(dev, ret, "cannot request the interrupt\n");

	ret = devm_iio_device_register(dev, indio_dev);
	if (ret)
		return dev_err_probe(dev, ret, "cannot register\n");

	debugfs_create_file("statistics", 0444, iio_get_debugfs_dentry(indio_dev), st,
			    &iis3dwb_statistics_fops);

	return 0;
}

static const struct of_device_id iis3dwb_of_match[] = {
	{ .compatible = "st,iis3dwb" },
	{ }
};
MODULE_DEVICE_TABLE(of, iis3dwb_of_match);

static const struct spi_device_id iis3dwb_id_table[] = {
	{ .name = "iis3dwb" },
	{ }
};
MODULE_DEVICE_TABLE(spi, iis3dwb_id_table);

static struct spi_driver iis3dwb_driver = {
	.driver = {
		.name = "iis3dwb",
		.of_match_table = iis3dwb_of_match,
		.probe_type = PROBE_PREFER_ASYNCHRONOUS,
	},
	.probe = iis3dwb_probe,
	.id_table = iis3dwb_id_table,
};
module_spi_driver(iis3dwb_driver);

MODULE_AUTHOR("Syed Waqar Ul Haq <s.wiki1998@gmail.com>");
MODULE_DESCRIPTION("ST IIS3DWB vibration sensor");
MODULE_LICENSE("GPL");
