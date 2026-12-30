/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Time of samples that are read in blocks
 *
 * The interrupt comes with a known sample, but the processor notices it after a
 * variable delay: normally some microseconds, but much more when the system is
 * busy. The delay is never negative. The interrupts that came through fastest
 * therefore show the true time best, and all others are ignored.
 *
 * Time is modelled as a straight line over the sample number. In every window
 * the smallest delay is searched separately in both halves. The difference
 * between them is an error of the period, the second one an error of the phase.
 * Both are corrected over the next window, so that the time never jumps.
 */
#ifndef SAMPLE_CLOCK_H
#define SAMPLE_CLOCK_H

#include <linux/limits.h>
#include <linux/math64.h>
#include <linux/minmax.h>
#include <linux/types.h>

#define SAMPLE_CLOCK_SHIFT		16	/* fractional bits of periods in ns */
#define SAMPLE_CLOCK_ACQUIRE	3	/* 1/4, 1/2 and 1 s after the start */

struct sample_clock {
	bool valid;
	s64 nominal_fp;		/* period according to the data sheet */
	s64 period_fp;		/* estimated period */
	s64 step_fp;		/* period plus correction of the phase */
	s64 base;		/* time of sample @base_index */
	u32 base_index;
	s64 min_delay[2];	/* in the halves of the window */
	u32 window;		/* length in samples */
	u32 full_window;
	unsigned int windows;
};

/* Exact for up to 2^31 samples after the start of a window. */
static inline s64 sample_clock_time(const struct sample_clock *clock, u32 index)
{
	return clock->base + ((clock->step_fp * (u32)(index - clock->base_index)) >>
			      SAMPLE_CLOCK_SHIFT);
}

static inline void sample_clock_init(struct sample_clock *clock, u32 rate_mhz)
{
	/* Period in ns = 10^12 / rate in mHz */
	*clock = (struct sample_clock){
		.nominal_fp = div_u64(1000000000000ULL << SAMPLE_CLOCK_SHIFT, rate_mhz),
		.full_window = max(rate_mhz / 1000, 64U),
	};
	clock->period_fp = clock->nominal_fp;
	clock->window = clock->full_window >> (SAMPLE_CLOCK_ACQUIRE - 1);
}

/*
 * The time over a gap is unknown: it starts again with the next block. What has
 * been learned about the period remains valid.
 */
static inline void sample_clock_restart(struct sample_clock *clock, u32 last_index)
{
	if (clock->valid)
		clock->base = sample_clock_time(clock, last_index);
	clock->valid = false;
}

static inline void sample_clock_new_window(struct sample_clock *clock)
{
	clock->min_delay[0] = S64_MAX;
	clock->min_delay[1] = S64_MAX;
}

/* Call for every block before the times of its samples are used. */
static inline void sample_clock_begin(struct sample_clock *clock, u32 first,
				      u32 count, s64 arrival)
{
	if (clock->valid)
		return;

	/* Never earlier than what has been handed out before the restart */
	clock->base = max(arrival - ((clock->period_fp * count) >> SAMPLE_CLOCK_SHIFT),
			  clock->base);
	clock->base_index = first - 1;
	clock->step_fp = clock->period_fp;
	clock->valid = true;
	sample_clock_new_window(clock);
}

/* Call for every block after its times have been used. */
static inline void sample_clock_end(struct sample_clock *clock, u32 last, s64 arrival)
{
	u32 n = last - clock->base_index;
	unsigned int half = n > clock->window / 2;
	s64 delay = arrival - sample_clock_time(clock, last);
	s64 limit = div_s64(clock->nominal_fp, 20);
	s64 slope, phase, base;
	s32 distance;

	clock->min_delay[half] = min(clock->min_delay[half], delay);
	if (n < clock->window)
		return;

	base = sample_clock_time(clock, last);
	if (clock->min_delay[0] == S64_MAX) {
		/* One block covers it all or half of it has been lost. */
		slope = 0;
		phase = clock->min_delay[1];
	} else {
		/* Error of the period, and of the time at the end */
		distance = max(n / 2, 1U);
		phase = clamp(clock->min_delay[1] - clock->min_delay[0],
			      -(s64)NSEC_PER_SEC, (s64)NSEC_PER_SEC);
		slope = div_s64(phase * (1 << SAMPLE_CLOCK_SHIFT), distance);
		/* The smallest delay is at the start of the half if it grows. */
		phase = clock->min_delay[1] + max(phase, 0);
	}

	/* The delays were measured against @step_fp, not against @period_fp. */
	slope += clock->step_fp;
	/*
	 * No sensor is that far off: the system was too busy for this window to
	 * tell anything about the period.
	 */
	if (abs(slope - clock->nominal_fp) > limit)
		slope = clock->period_fp;

	if (++clock->windows < SAMPLE_CLOCK_ACQUIRE) {
		clock->period_fp = slope;
		clock->window = min(clock->window * 2, clock->full_window);
	} else {
		clock->period_fp += div_s64(slope - clock->period_fp, 4);
	}

	phase = clamp(phase, -(s64)NSEC_PER_SEC, (s64)NSEC_PER_SEC);
	phase = div_s64(phase * (1 << SAMPLE_CLOCK_SHIFT), (s32)clock->window);
	clock->step_fp = clock->period_fp + clamp(phase, -limit, limit);
	clock->base = base;
	clock->base_index = last;
	sample_clock_new_window(clock);
}

#endif
