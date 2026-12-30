// SPDX-License-Identifier: GPL-2.0-only
/*
 * Model of the IIS3DWB behind an SPI controller, for the tests of its driver
 *
 * The model is an SPI controller and an interrupt controller in one. Registers,
 * memory, watermark and the level of INT1 follow the datasheet, and transfers
 * take as long as on a real bus. It is strict: everything that the datasheet
 * does not allow is counted as a violation.
 *
 * Module parameters inject faults while the driver is running. Signal: x is a
 * sine wave of 50 Hz with optional impacts, y the lower 16 bits of the sample
 * number, z 1 g. With counter=0, y is half of x, as on a machine.
 */

#include <linux/bitfield.h>
#include <linux/delay.h>
#include <linux/fixp-arith.h>
#include <linux/hrtimer.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/irqdomain.h>
#include <linux/jhash.h>
#include <linux/math.h>
#include <linux/math64.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/sched/task_stack.h>
#include <linux/spi/spi.h>
#include <linux/spinlock.h>

#define RATE_HZ		26667
#define SIGNAL_HZ	50
#define IMPACT_MHZ	88434	/* outer race of a 6205 bearing at 1480 r/min */
#define RESONANCE_HZ	4500
#define HALF_LIFE	8	/* of an impact, in samples */
#define MAX_SPI_HZ	10000000
#define FIFO_SIZE	512
#define FIFO_WORD	7
#define TURN_ON_US	10000
#define RESET_US	50

#define FIFO_CTRL1	0x07
#define FIFO_CTRL2	0x08
#define FIFO_CTRL3	0x09
#define FIFO_CTRL4	0x0a
#define INT1_CTRL	0x0d
#define WHO_AM_I	0x0f
#define CTRL1_XL	0x10
#define CTRL3_C		0x12
#define CTRL4_C		0x13
#define STATUS		0x1e
#define OUT_TEMP	0x20
#define OUT_ACCEL	0x28
#define FIFO_STATUS1	0x3a
#define FIFO_STATUS2	0x3b
#define FREQ_FINE	0x63
#define FIFO_DATA	0x78
#define REGISTERS	0x80

static int identity = 0x7b;
module_param(identity, int, 0644);
MODULE_PARM_DESC(identity, "content of WHO_AM_I");
static int freq_fine;
module_param(freq_fine, int, 0644);
MODULE_PARM_DESC(freq_fine, "content of INTERNAL_FREQ_FINE, steps of 0.15 %");
static int rate_ppm;
module_param(rate_ppm, int, 0644);
MODULE_PARM_DESC(rate_ppm, "true deviation of the sampling rate");
static int stuck = -1;
module_param(stuck, int, 0644);
MODULE_PARM_DESC(stuck, "every byte from the sensor has this value, -1: off");
static int fail_transfers;
module_param(fail_transfers, int, 0644);
MODULE_PARM_DESC(fail_transfers, "number of messages that fail with an I/O error");
static int bad_tags;
module_param(bad_tags, int, 0644);
MODULE_PARM_DESC(bad_tags, "number of bursts with a damaged word");
static int stall_ms;
module_param(stall_ms, int, 0644);
MODULE_PARM_DESC(stall_ms, "delay before the next burst, once");
static int amplitude = 1000;
module_param(amplitude, int, 0644);
MODULE_PARM_DESC(amplitude, "peak value of the signal in digits of the 16 g range");
static int impact;
module_param(impact, int, 0644);
MODULE_PARM_DESC(impact, "peak value of the impacts of a damaged bearing, in the same digits");
static int noise;
module_param(noise, int, 0644);
MODULE_PARM_DESC(noise, "peak value of the noise on all axes, in the same digits");
static int counter = 1;
module_param(counter, int, 0644);
MODULE_PARM_DESC(counter, "1: the y axis contains the sample number");
static int violations;
module_param(violations, int, 0644);
MODULE_PARM_DESC(violations, "number of accesses that the datasheet forbids");

static unsigned long long power_time_ns;
module_param(power_time_ns, ullong, 0444);
MODULE_PARM_DESC(power_time_ns, "when the sensor was switched on, CLOCK_MONOTONIC");

struct model {
	struct device *dev;
	struct irq_domain *domain;
	unsigned int virq;
	struct hrtimer timer;

	/* Protects everything below */
	raw_spinlock_t lock;
	u8 regs[REGISTERS];
	bool masked;
	bool power;
	bool batching;
	ktime_t power_time;	/* sample 0 is taken one period later */
	ktime_t reset_time;
	u64 rate_uhz;
	u64 fifo_first;		/* number of the oldest sample in the memory */
	u64 last_output;	/* newest sample that has been read from OUT */
	bool overrun_latched;
	bool word_valid;	/* the word that is being read */
};

static struct model *the_model;

#define VIOLATION(_format, ...) do {					\
	violations++;							\
	pr_err("iis3dwb_model violation: " _format "\n", ##__VA_ARGS__);		\
} while (0)

/* ---- Sensor ------------------------------------------------------------- */

static void model_defaults(struct model *m)
{
	memset(m->regs, 0, sizeof(m->regs));
	m->regs[CTRL3_C] = 0x04;
	m->power = false;
	m->batching = false;
	m->overrun_latched = false;
}

/* Samples since the sensor was switched on */
static u64 model_produced(struct model *m)
{
	if (!m->power)
		return 0;
	return mul_u64_u64_div_u64(ktime_to_ns(ktime_sub(ktime_get(), m->power_time)),
				   m->rate_uhz, 1000000ULL * NSEC_PER_SEC);
}

static ktime_t model_time_of(struct model *m, u64 number)
{
	return ktime_add_ns(m->power_time,
			    mul_u64_u64_div_u64(number, 1000000ULL * NSEC_PER_SEC,
						m->rate_uhz) + 1);
}

static unsigned int model_level(struct model *m)
{
	u64 produced = model_produced(m);

	if (!m->batching)
		return 0;
	if (produced - m->fifo_first > FIFO_SIZE) {
		m->fifo_first = produced - FIFO_SIZE;
		m->overrun_latched = true;
	}
	return produced - m->fifo_first;
}

static unsigned int model_watermark(struct model *m)
{
	return m->regs[FIFO_CTRL1] | (m->regs[FIFO_CTRL2] & 1) << 8;
}

static bool model_line(struct model *m)
{
	unsigned int watermark = model_watermark(m);

	return (m->regs[INT1_CTRL] & BIT(3)) && watermark && model_level(m) >= watermark;
}

/* Looks at the line again when the watermark will be reached. */
static void model_schedule(struct model *m)
{
	unsigned int watermark = model_watermark(m);

	if (m->masked || !m->batching || !(m->regs[INT1_CTRL] & BIT(3)) || !watermark)
		return;
	hrtimer_start(&m->timer, model_time_of(m, m->fifo_first + watermark),
		      HRTIMER_MODE_ABS_HARD);
}

static enum hrtimer_restart model_timer(struct hrtimer *timer)
{
	struct model *m = container_of(timer, struct model, timer);
	bool fire;

	scoped_guard(raw_spinlock_irqsave, &m->lock) {
		fire = !m->masked && model_line(m);
		if (!fire)
			model_schedule(m);
	}
	if (fire)
		generic_handle_irq_safe(m->virq);

	return HRTIMER_NORESTART;
}

/* The housing rings and fades out after every impact. */
static s64 model_impact(u64 number)
{
	u32 phase, samples;

	div_u64_rem(number * IMPACT_MHZ, RATE_HZ * 1000, &phase);
	samples = phase / IMPACT_MHZ;
	if (samples >= HALF_LIFE * 16)
		return 0;
	return ((s64)fixp_sin32_rad(samples * RESONANCE_HZ % RATE_HZ, RATE_HZ) * impact) >>
	       (31 + samples / HALF_LIFE);
}

static s16 model_axis(struct model *m, u64 number, int axis)
{
	static const u8 digits_shift[] = { 3, 0, 2, 1 };	/* 2, 16, 4, 8 g */
	unsigned int shift = digits_shift[FIELD_GET(GENMASK(3, 2), m->regs[CTRL1_XL])];
	u32 position;
	int value;

	/* Nothing is valid before the turn-on time is over. */
	if (number < (u64)RATE_HZ * TURN_ON_US / USEC_PER_SEC)
		return S16_MIN;
	if (axis == 1 && counter)
		return (s16)number;
	if (axis == 2) {
		value = 2049;
	} else {
		div_u64_rem(number, RATE_HZ, &position);
		position = position * SIGNAL_HZ % RATE_HZ;
		value = ((s64)fixp_sin32_rad(position, RATE_HZ) * amplitude) >> 31;
		value = (value + model_impact(number)) >> axis;
	}
	/* Each byte is calculated on its own: a sample must keep its noise. */
	if (noise > 0)
		value += (int)reciprocal_scale(jhash_2words(number, axis, 0),
					       2 * noise + 1) - noise;
	return clamp(value * (1 << shift), S16_MIN + 1, S16_MAX);
}

static u8 model_fifo_byte(struct model *m, unsigned int offset)
{
	s16 value;

	if (offset == 0) {
		m->word_valid = model_level(m) > 0;
		return m->word_valid ? 0x02 << 3 | (m->fifo_first & 3) << 1 : 0;
	}
	if (!m->word_valid)
		return 0;
	value = model_axis(m, m->fifo_first, (offset - 1) / 2);
	if (offset == FIFO_WORD - 1)
		m->fifo_first++;

	return offset & 1 ? value & 0xff : (value >> 8) & 0xff;
}

static u8 model_read(struct model *m, unsigned int address)
{
	unsigned int level;
	u64 newest;
	u8 value;

	if ((m->regs[CTRL3_C] & 1) &&
	    ktime_us_delta(ktime_get(), m->reset_time) >= RESET_US)
		model_defaults(m);
	if ((m->regs[CTRL3_C] & 1) && address != CTRL3_C)
		VIOLATION("read of %#04x during the reset", address);

	switch (address) {
	case WHO_AM_I:
		return identity;
	case FREQ_FINE:
		return freq_fine;
	case STATUS:
		newest = model_produced(m);
		return newest > m->last_output ? 0x05 : 0x04;
	case OUT_TEMP:
		return m->power ? 0x00 : 0x55;
	case OUT_TEMP + 1:
		return m->power ? 0x0a : 0x55;	/* 35 degrees */
	case OUT_ACCEL ... OUT_ACCEL + 5:
		if (address == OUT_ACCEL)
			m->last_output = model_produced(m);
		newest = model_axis(m, m->last_output, (address - OUT_ACCEL) / 2);
		return address & 1 ? (newest >> 8) & 0xff : newest & 0xff;
	case FIFO_STATUS1:
		return model_level(m) & 0xff;
	case FIFO_STATUS2:
		level = model_level(m);
		value = level >> 8;
		if (m->overrun_latched)
			value |= BIT(3);
		if (level == FIFO_SIZE)
			value |= BIT(6) | BIT(5);
		if (level >= model_watermark(m))
			value |= BIT(7);
		m->overrun_latched = false;
		return value;
	case FIFO_DATA ... FIFO_DATA + FIFO_WORD - 1:
		return model_fifo_byte(m, address - FIFO_DATA);
	default:
		return m->regs[address];
	}
}

static void model_write(struct model *m, unsigned int address, u8 value)
{
	/* Bits that a driver may set; the datasheet demands 0 for all others. */
	static const u8 allowed[REGISTERS] = {
		[FIFO_CTRL1] = 0xff, [FIFO_CTRL2] = 0x81, [FIFO_CTRL3] = 0x0f,
		[FIFO_CTRL4] = 0xf7, [INT1_CTRL] = 0x7d, [CTRL1_XL] = 0xfe,
		[CTRL3_C] = 0xfd, [CTRL4_C] = 0x2e,
	};

	if (m->regs[CTRL3_C] & 1)
		VIOLATION("write to %#04x during the reset", address);
	if (!allowed[address] || (value & ~allowed[address]))
		VIOLATION("write of %#04x to %#04x", value, address);
	m->regs[address] = value;

	switch (address) {
	case CTRL3_C:
		if (value & 1)
			m->reset_time = ktime_get();
		break;
	case CTRL1_XL:
		if ((value >> 5) != 0 && (value >> 5) != 5)
			VIOLATION("invalid mode %#04x", value);
		m->batching = false;
		m->power = value >> 5;
		m->power_time = ktime_get();
		if (m->power)
			power_time_ns = ktime_to_ns(m->power_time);
		m->rate_uhz = RATE_HZ * (u64)(1000000 + rate_ppm);
		m->last_output = 0;
		break;
	case FIFO_CTRL4:
		m->batching = m->power && value == 0x06 && m->regs[FIFO_CTRL3] == 0x0a;
		m->fifo_first = model_produced(m);
		m->overrun_latched = false;
		break;
	}
}

/* ---- SPI controller ----------------------------------------------------- */

static bool model_dma_safe(const void *buffer)
{
	return !buffer || (virt_addr_valid(buffer) && !object_is_on_stack(buffer));
}

static void model_transfer(struct model *m, struct spi_transfer *t, int *address,
			   bool *read)
{
	const u8 *tx = t->tx_buf;
	u8 *rx = t->rx_buf;

	guard(raw_spinlock_irqsave)(&m->lock);

	for (unsigned int i = 0; i < t->len; i++) {
		u8 value = 0;

		if (*address < 0) {
			*read = tx && (tx[i] & BIT(7));
			*address = tx ? tx[i] & 0x7f : 0;
		} else {
			if (*read)
				value = model_read(m, *address);
			else if (tx)
				model_write(m, *address, tx[i]);
			/* The address wraps around within the memory. */
			if (*address == FIFO_DATA + FIFO_WORD - 1)
				*address = FIFO_DATA;
			else if (m->regs[CTRL3_C] & 0x04)
				*address = (*address + 1) & 0x7f;
		}
		if (rx)
			rx[i] = stuck >= 0 ? stuck : value;
	}
}

static int model_transfer_one_message(struct spi_controller *ctlr, struct spi_message *msg)
{
	struct model *m = spi_controller_get_devdata(ctlr);
	struct spi_device *spi = msg->spi;
	unsigned int length = 0;
	struct spi_transfer *t;
	bool read = false;
	int address = -1;

	msg->status = 0;
	msg->actual_length = 0;
	if (fail_transfers > 0) {
		fail_transfers--;
		msg->status = -EIO;
		goto out;
	}
	if ((spi->mode & SPI_MODE_X_MASK) != SPI_MODE_0 &&
	    (spi->mode & SPI_MODE_X_MASK) != SPI_MODE_3)
		VIOLATION("SPI mode %#x", spi->mode);

	list_for_each_entry(t, &msg->transfers, transfer_list) {
		if (t->speed_hz > MAX_SPI_HZ)
			VIOLATION("SPI clock %u Hz", t->speed_hz);
		if (!model_dma_safe(t->tx_buf) || !model_dma_safe(t->rx_buf))
			VIOLATION("buffer not suitable for DMA");
		if (t->len > FIFO_WORD && stall_ms > 0) {
			msleep(stall_ms);
			stall_ms = 0;
		}
		fsleep(DIV_ROUND_UP(t->len * 8 * 1000, t->speed_hz / 1000));
		model_transfer(m, t, &address, &read);
		if (t->len > FIFO_WORD && t->rx_buf && bad_tags > 0) {
			bad_tags--;
			((u8 *)t->rx_buf)[t->len - FIFO_WORD] ^= 0x18;
		}
		length += t->len;
	}
	msg->actual_length = length;
	scoped_guard(raw_spinlock_irqsave, &m->lock)
		model_schedule(m);
out:
	spi_finalize_current_message(ctlr);

	return 0;
}

/* ---- Interrupt controller ------------------------------------------------ */

static void model_irq_mask(struct irq_data *data)
{
	struct model *m = irq_data_get_irq_chip_data(data);

	guard(raw_spinlock_irqsave)(&m->lock);
	m->masked = true;
}

static void model_irq_unmask(struct irq_data *data)
{
	struct model *m = irq_data_get_irq_chip_data(data);

	guard(raw_spinlock_irqsave)(&m->lock);
	m->masked = false;
	model_schedule(m);
}

static int model_irq_set_type(struct irq_data *data, unsigned int type)
{
	return type == IRQ_TYPE_LEVEL_HIGH ? 0 : -EINVAL;
}

static const struct irq_chip model_irq_chip = {
	.name = "iis3dwb-model",
	.irq_mask = model_irq_mask,
	.irq_unmask = model_irq_unmask,
	.irq_set_type = model_irq_set_type,
};

static int model_irq_map(struct irq_domain *domain, unsigned int virq, irq_hw_number_t hwirq)
{
	struct model *m = domain->host_data;

	irq_set_chip_and_handler(virq, &model_irq_chip, handle_level_irq);
	irq_set_chip_data(virq, m);
	m->virq = virq;

	return 0;
}

static const struct irq_domain_ops model_irq_ops = {
	.map = model_irq_map,
	.xlate = irq_domain_xlate_twocell,
};

/* ---- Loose supply wire --------------------------------------------------- */

static int model_glitch_set(const char *value, const struct kernel_param *kp)
{
	struct model *m = the_model;

	if (!m)
		return -ENODEV;
	guard(raw_spinlock_irqsave)(&m->lock);
	model_defaults(m);

	return 0;
}

static const struct kernel_param_ops model_glitch_ops = {
	.set = model_glitch_set,
};
module_param_cb(glitch, &model_glitch_ops, NULL, 0200);
MODULE_PARM_DESC(glitch, "write: the sensor loses its supply for a moment");

/* ---- Device -------------------------------------------------------------- */

static void model_remove_domain(void *data)
{
	struct model *m = data;

	hrtimer_cancel(&m->timer);
	irq_dispose_mapping(irq_find_mapping(m->domain, 0));
	irq_domain_remove(m->domain);
}

static int model_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct spi_controller *ctlr;
	struct model *m;
	int ret;

	ctlr = devm_spi_alloc_host(dev, sizeof(*m));
	if (!ctlr)
		return -ENOMEM;
	m = spi_controller_get_devdata(ctlr);
	m->dev = dev;
	m->masked = true;
	raw_spin_lock_init(&m->lock);
	model_defaults(m);
	hrtimer_setup(&m->timer, model_timer, CLOCK_MONOTONIC, HRTIMER_MODE_ABS_HARD);

	m->domain = irq_domain_create_linear(dev_fwnode(dev), 1, &model_irq_ops, m);
	if (!m->domain)
		return -ENOMEM;
	ret = devm_add_action_or_reset(dev, model_remove_domain, m);
	if (ret)
		return ret;

	ctlr->dev.of_node = dev->of_node;
	ctlr->num_chipselect = 1;
	ctlr->mode_bits = SPI_CPOL | SPI_CPHA;
	ctlr->max_speed_hz = 250000000;		/* like the Raspberry Pi */
	ctlr->transfer_one_message = model_transfer_one_message;
	the_model = m;

	return devm_spi_register_controller(dev, ctlr);
}

static const struct of_device_id model_of_match[] = {
	{ .compatible = "mcm,iis3dwb-model" },
	{ }
};
MODULE_DEVICE_TABLE(of, model_of_match);

static struct platform_driver model_driver = {
	.driver = {
		.name = "iis3dwb-model",
		.of_match_table = model_of_match,
		.suppress_bind_attrs = true,
	},
	.probe = model_probe,
};
module_platform_driver(model_driver);

MODULE_AUTHOR("Syed Waqar Ul Haq <s.wiki1998@gmail.com>");
MODULE_DESCRIPTION("Model of the IIS3DWB for the tests of its driver");
MODULE_LICENSE("GPL");
