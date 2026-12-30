/* SPDX-License-Identifier: MIT */
/* Data for the diagrams in the manuals, computed with the code of the project */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sample_clock.h"
#undef min
#undef max
#undef clamp
#undef abs
#include "analysis.c" /* the spectrum of the envelope is private */

#define RATE 26667.0
#define G 9.80665
#define SHAFT (1480.0 / 60.0)

static const struct bearing b6205 = {9, 7.94, 39.04, 0.0};
static const double band[2] = {2000.0, 6000.0};
static float samples[WINDOW];

static double uniform(void)
{
	return (rand() + 1.0) / (RAND_MAX + 2.0);
}

static double noise(void)
{
	return sqrt(-2.0 * log(uniform())) * cos(2.0 * M_PI * uniform());
}

static FILE *create(const char *folder, const char *name, const char *columns)
{
	char path[300];
	FILE *file;

	snprintf(path, sizeof(path), "%s/%s", folder, name);
	file = fopen(path, "w");
	if (!file) {
		perror(path);
		exit(1);
	}
	fprintf(file, "%s\n", columns);
	return file;
}

/*
 * Error of the sample time: time of the interrupt against the driver's clock.
 * The sensor is 0.07 % off its calibration, half a step of the register.
 */
static void clock_error(const char *folder)
{
	FILE *file = create(folder, "clock.csv", "time_s,arrival_ms,clock_us");
	struct sample_clock clock;
	double rate = RATE * 1.0007, now = 100.0, stall_end = 0.0, next = 1.7;
	u32 index = 0;

	srand(1);
	sample_clock_init(&clock, (u32)(RATE * 1000));
	while (now < 115.0) {
		double arrival;

		now += 128 / rate;
		arrival = now + 5e-6 - 50e-6 * log(uniform());
		if (now - 100.0 > next) {
			stall_end = now + 0.012;
			next += 1.7;
		}
		arrival = fmax(arrival, stall_end);
		sample_clock_begin(&clock, index, 128, (s64)(arrival * 1e9));
		index += 128;
		fprintf(file, "%.4f,%.4f,%.2f\n", now - 100.0, (arrival - now) * 1e3,
			((double)sample_clock_time(&clock, index - 1) * 1e-9 - now) * 1e6);
		sample_clock_end(&clock, index - 1, (s64)(arrival * 1e9));
	}
	fclose(file);
}

static void damaged(double strength)
{
	double frequency = bearing_frequency(&b6205, BEARING_OUTER, SHAFT), next = 0.001;

	for (size_t i = 0; i < WINDOW; i++)
		samples[i] = (float)(G + noise());
	while (next < WINDOW / RATE) {
		for (size_t i = (size_t)(next * RATE) + 1; i < WINDOW; i++) {
			double t = (double)i / RATE - next;

			if (t > 0.004)
				break;
			samples[i] += (float)(strength * exp(-t * 1500.0) * sin(2.0 * M_PI * 4500.0 * t));
		}
		next += 1.01 / frequency * (1.0 + 0.005 * noise());
	}
}

static void envelope(const char *folder)
{
	FILE *file = create(folder, "envelope.csv", "frequency_hz,sound,damaged");
	struct analysis *a = analysis_new(&b6205, band);
	static double lines[2][WINDOW / 2];
	struct axis_result r;

	for (int i = 0; i < 2; i++) {
		srand(7);
		damaged(i ? 3.0 : 0.0);
		analysis_run(a, samples, RATE, SHAFT, &r);
		for (size_t k = 0; k < WINDOW / 2; k++)
			lines[i][k] = 4.0 * cabsf(a->envelope[k]) / WINDOW;
	}
	for (size_t k = 5; k * RATE / WINDOW < 400.0; k++)
		fprintf(file, "%.3f,%.5f,%.5f\n", (double)k * RATE / WINDOW, lines[0][k], lines[1][k]);
	fclose(file);
	analysis_free(a);
}

static void sensitivity(const char *folder)
{
	FILE *file = create(folder, "sensitivity.csv", "strength,lowest,middle,highest");
	struct analysis *a = analysis_new(&b6205, band);

	for (int step = 0; step <= 16; step++) {
		double strength = 0.25 * step, sum = 0.0, low = 1e9, high = 0.0;

		srand(11);
		for (int i = 0; i < 20; i++) {
			struct axis_result r;

			damaged(strength);
			analysis_run(a, samples, RATE, SHAFT, &r);
			sum += log(r.bearing[BEARING_OUTER]);
			low = fmin(low, r.bearing[BEARING_OUTER]);
			high = fmax(high, r.bearing[BEARING_OUTER]);
		}
		fprintf(file, "%.2f,%.3f,%.3f,%.3f\n", strength, low, exp(sum / 20.0), high);
	}
	fclose(file);
	analysis_free(a);
}

static void response(const char *folder)
{
	FILE *file = create(folder, "response.csv", "frequency_hz,ratio");
	struct analysis *a = analysis_new(&b6205, band);

	for (double f = 3.0; f < 3000.0; f *= 1.03) {
		struct axis_result r;

		for (size_t i = 0; i < WINDOW; i++)
			samples[i] = (float)(sqrt(2.0) * 2.0 * M_PI * f * 1e-3 *
					     sin(2.0 * M_PI * f * (double)i / RATE));
		analysis_run(a, samples, RATE, 0.0, &r);
		fprintf(file, "%.3f,%.6f\n", f, r.velocity_rms);
	}
	fclose(file);
	analysis_free(a);
}

int main(int argc, char **argv)
{
	const char *folder = argc > 1 ? argv[1] : ".";

	clock_error(folder);
	envelope(folder);
	sensitivity(folder);
	response(folder);
	return 0;
}
