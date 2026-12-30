// SPDX-License-Identifier: GPL-2.0-only
/*
 * Accuracy of the reconstructed time under different loads
 *
 * The interrupt comes when the memory of the sensor is filled up to the
 * watermark. The system answers after a random delay and reads everything that
 * is there by then, as the driver does. If more than 512 samples have come, the
 * memory is discarded.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "sample_clock.h"

#define RATE 26667.0
#define WATERMARK 128
#define FIFO 512
#define START 100.0
#define SETTLED 105.0
#define END 220.0

struct load {
	const char *name;
	double ppm;		/* true deviation of the sensor */
	double known_ppm;	/* the part of it that the sensor reports */
	double wander_ppm;	/* slow change of it with a period of 60 s */
	double jitter;		/* mean of exponentially distributed delays in s */
	double stall;		/* one stall of this length... */
	double every;		/* ...in this time */
	double limit_us;	/* allowed error of the time from 5 s on */
	double start_limit_us;	/* and before */
	double limit_ppm;	/* allowed error of the period */
};

static double times[4096];	/* true time of the last samples */
static u32 produced;
static double now;

/* True time of a sample, at most 4096 behind the newest one */
static double time_of(const struct load *load, u32 index)
{
	while (produced <= index) {
		now += 1 / (RATE * (1 + (load->ppm + load->wander_ppm *
					 sin(2 * M_PI * now / 60)) * 1e-6));
		times[produced++ % 4096] = now;
	}
	return times[index % 4096];
}

static double uniform(void)
{
	return (rand() + 1.0) / (RAND_MAX + 2.0);
}

static int run(const struct load *load)
{
	double stall_end = 0, next_stall = load->every, free_at = 0;
	double worst = 0, worst_start = 0, worst_ppm = 0, begin = 0;
	unsigned int overruns = 0;
	struct sample_clock clock;
	s64 previous = 0;
	u32 index = 0;		/* of the next sample to read */
	u32 number = 0;		/* as the driver counts, without lost ones */

	srand(1);
	produced = 0;
	now = START;
	sample_clock_init(&clock, (u32)(RATE * 1000 * (1 + load->known_ppm * 1e-6)));
	while (begin < END) {
		double reached = time_of(load, index + WATERMARK - 1);
		double arrival = reached + 5e-6 - load->jitter * log(uniform()), read_at;
		u32 level = WATERMARK;

		if (load->stall > 0 && reached - START > next_stall) {
			stall_end = reached + load->stall;
			next_stall += load->every;
		}
		arrival = fmax(fmax(arrival, stall_end), free_at);
		read_at = arrival + 50e-6;
		free_at = read_at + 800e-6;
		while (level <= FIFO && time_of(load, index + level) <= read_at)
			level++;
		if (level > FIFO) {
			while (time_of(load, index) <= free_at)
				index++;
			sample_clock_restart(&clock, number - 1);
			overruns++;
			continue;
		}

		sample_clock_begin(&clock, number, WATERMARK, (s64)(arrival * 1e9));
		for (u32 i = 0; i < level; i++, index++, number++) {
			s64 time = sample_clock_time(&clock, number);
			double error;

			begin = time_of(load, index);
			error = fabs(time * 1e-9 - begin);
			if (time <= previous) {
				printf("FAIL %s: time goes back\n", load->name);
				return 1;
			}
			previous = time;
			if (begin > SETTLED)
				worst = fmax(worst, error);
			else
				worst_start = fmax(worst_start, error);
			if (i == WATERMARK - 1)
				sample_clock_end(&clock, number, (s64)(arrival * 1e9));
		}
		if (begin > SETTLED) {
			double rate = RATE * (1 + (load->ppm + load->wander_ppm *
						   sin(2 * M_PI * begin / 60)) * 1e-6);

			worst_ppm = fmax(worst_ppm,
					 fabs(clock.period_fp / 65536.0 * rate / 1e9 - 1) * 1e6);
		}
	}

	bool ok = worst * 1e6 <= load->limit_us && worst_start * 1e6 <= load->start_limit_us &&
		  worst_ppm <= load->limit_ppm;
	printf("%s %-34s start %5.0f us, then %4.0f us, period %4.0f ppm, %u overruns\n",
	       ok ? "ok  " : "FAIL", load->name, worst_start * 1e6, worst * 1e6, worst_ppm, overruns);
	return !ok;
}

int main(void)
{
	static const struct load loads[] = {
		{ "quiet system", 0, 0, 0, 10e-6, 0, 0, 20, 100, 20 },
		/* The value of the sensor has steps of 0.15 %. */
		{ "calibrated sensor, 3 % fast", 30700, 30000, 0, 10e-6, 0, 0, 20, 300, 20 },
		{ "calibrated sensor, 3 % slow", -30700, -30000, 0, 10e-6, 0, 0, 20, 300, 20 },
		{ "uncalibrated sensor, 3 % fast", 30000, 0, 0, 10e-6, 0, 0, 200, 10000, 200 },
		{ "drifting sensor", 5000, 4500, 2000, 10e-6, 0, 0, 1000, 500, 1200 },
		{ "busy system, 1 ms late on average", 1000, 1500, 0, 1e-3, 0, 0, 500, 1500, 500 },
		/* The time after an overrun is as late as the interrupt that starts it. */
		{ "overloaded, 2 ms late on average", 1000, 1500, 0, 2e-3, 0, 0, 10000, 1500, 500 },
		{ "stalls of 10 ms every 0.5 s", -1000, -1500, 0, 50e-6, 0.010, 0.5, 50, 300, 50 },
		{ "overruns, 50 ms every 1.7 s", 1000, 1500, 0, 50e-6, 0.050, 1.7, 500, 500, 100 },
	};
	int failed = 0;

	for (size_t i = 0; i < sizeof(loads) / sizeof(loads[0]); i++)
		failed += run(&loads[i]);
	return failed;
}
