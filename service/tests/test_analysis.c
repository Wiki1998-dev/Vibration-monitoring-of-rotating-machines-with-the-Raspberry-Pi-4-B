// SPDX-License-Identifier: MIT
/* Analysis and alarms with signals whose result is known */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "alarm.h"
#include "analysis.h"
#include "dsp.h"

#define RATE 26667.0
#define G 9.80665

static int failures;
static const char *current;

#define CHECK(condition) do {								\
	if (!(condition)) {								\
		printf("FAIL %s, line %d: %s\n", current, __LINE__, #condition);	\
		failures++;								\
	}										\
} while (0)
#define CHECK_NEAR(value, expected, limit) do {						\
	double v_ = (value), e_ = (expected);						\
	if (!(fabs(v_ - e_) <= (limit))) {						\
		printf("FAIL %s, line %d: %s is %g, expected %g\n", current, __LINE__,	\
		       #value, v_, e_);							\
		failures++;								\
	}										\
} while (0)

/* 6205: 9 balls of 7.94 mm on 39.04 mm */
static const struct bearing b6205 = {9, 7.94, 39.04, 0.0};
static const double band[2] = {2000.0, 6000.0};
static float signal[WINDOW];

static double noise(void)
{
	double u = (rand() + 1.0) / (RAND_MAX + 2.0), v = (rand() + 1.0) / (RAND_MAX + 2.0);

	return sqrt(-2.0 * log(u)) * cos(2.0 * M_PI * v);
}

static struct axis_result analyse(const struct bearing *bearing, double shaft_hz)
{
	struct analysis *a = analysis_new(bearing, band);
	struct axis_result r;

	analysis_run(a, signal, RATE, shaft_hz, &r);
	analysis_free(a);
	return r;
}

static void sine(double frequency, double velocity_rms, double constant)
{
	double amplitude = velocity_rms * 1e-3 * sqrt(2.0) * 2.0 * M_PI * frequency;

	for (size_t i = 0; i < WINDOW; i++)
		signal[i] = (float)(constant + amplitude * sin(2.0 * M_PI * frequency * (double)i / RATE));
}

/* Impacts that excite a resonance of 4.5 kHz, hidden in noise */
static void damaged_bearing(double frequency, double strength, double slip)
{
	double next = 0.001;

	srand(7);
	for (size_t i = 0; i < WINDOW; i++)
		signal[i] = (float)(G + noise());
	while (next < WINDOW / RATE) {
		for (size_t i = (size_t)(next * RATE) + 1; i < WINDOW; i++) {
			double t = (double)i / RATE - next;

			if (t > 0.004)
				break;
			signal[i] += (float)(strength * exp(-t * 1500.0) * sin(2.0 * M_PI * 4500.0 * t));
		}
		next += (1.0 + slip) / frequency * (1.0 + 0.005 * noise());
	}
}

static void fourier_transform(void)
{
	struct fft *fft = fft_new(1024);
	static float complex data[1024], copy[1024];

	CHECK(fft_new(1000) == NULL);
	for (int i = 0; i < 1024; i++)
		copy[i] = data[i] = (float)noise() + (float)noise() * I;
	fft_forward(fft, data);
	double complex direct = 0; /* one line by definition */
	for (int i = 0; i < 1024; i++)
		direct += copy[i] * cexp(-2.0 * M_PI * I * 77.0 * i / 1024.0);
	CHECK_NEAR(cabs(data[77] - direct), 0.0, 1e-3);
	fft_inverse(fft, data);
	for (int i = 0; i < 1024; i++)
		if (cabsf(data[i] - copy[i]) > 1e-5f) {
			CHECK(!"inverse does not restore the data");
			break;
		}
	fft_free(fft);
}

static void velocity_of_a_sine(void)
{
	static const double frequencies[] = {12.0, 24.7, 50.0, 159.155, 500.3, 990.0};

	for (size_t i = 0; i < 6; i++) {
		sine(frequencies[i], 4.5, G);
		struct axis_result r = analyse(&b6205, 0.0);

		CHECK_NEAR(r.velocity_rms, 4.5, 4.5 * 0.01);
		CHECK_NEAR(r.kurtosis, 1.5, 0.05);
	}
	/* 1 g peak at 159.155 Hz is 9.81 mm/s peak: the usual check of a calibrator */
	sine(159.155, G / sqrt(2.0), 0.0);
	CHECK_NEAR(analyse(&b6205, 0.0).accel_peak, G, 0.02);
}

static void severity_ignores_other_frequencies(void)
{
	sine(3.0, 20.0, G);
	CHECK(analyse(&b6205, 0.0).velocity_rms < 0.2);
	sine(1100.0, 20.0, G);
	CHECK(analyse(&b6205, 0.0).velocity_rms < 0.2);
	sine(50.0, 0.0, G);
	CHECK(analyse(&b6205, 0.0).velocity_rms < 0.001);
}

static void bearing_frequencies(void)
{
	/* Multiples of the shaft speed published for the 6205: 3.585, 5.415, 4.71 */
	CHECK_NEAR(bearing_frequency(&b6205, BEARING_OUTER, 1.0), 3.585, 0.002);
	CHECK_NEAR(bearing_frequency(&b6205, BEARING_INNER, 1.0), 5.415, 0.002);
	CHECK_NEAR(bearing_frequency(&b6205, BEARING_BALL, 1.0), 4.7135, 0.002);
	CHECK_NEAR(bearing_frequency(&b6205, BEARING_CAGE, 1.0), 0.3983, 0.001);
}

static void finds_the_damaged_part(void)
{
	const double shaft = 24.7;

	for (int part = 0; part < BEARING_CAGE; part++) {
		damaged_bearing(bearing_frequency(&b6205, (enum bearing_part)part, shaft), 6.0, 0.01);
		struct axis_result r = analyse(&b6205, shaft);

		for (int other = 0; other < BEARING_PARTS; other++) {
			if (other == part)
				CHECK(r.bearing[other] > 10.0);
			else
				CHECK(r.bearing[other] < 5.0);
		}
		CHECK(r.velocity_rms < 0.5); /* the severity does not show it */
	}
}

static void sound_bearing_gives_no_line(void)
{
	double worst = 0.0;

	srand(3);
	for (int round = 0; round < 100; round++) {
		for (size_t i = 0; i < WINDOW; i++)
			signal[i] = (float)(noise() + 3.0 * sin(2.0 * M_PI * 24.7 * (double)i / RATE));
		struct axis_result r = analyse(&b6205, 24.7);

		for (int part = 0; part < BEARING_PARTS; part++)
			worst = fmax(worst, r.bearing[part]);
	}
	printf("     highest value of a sound bearing in 400: %.2f\n", worst);
	CHECK(worst < 5.0);
}

static void alarm_needs_confirmation_and_hysteresis(void)
{
	const double limits[3] = {1.4, 2.8, 4.5};
	struct alarm a;

	alarm_init(&a, limits, 3, 3);
	for (int i = 0; i < 9; i++) /* single impacts */
		CHECK(alarm_update(&a, i % 3 == 0 ? 9.0 : 1.0) == 0);
	CHECK(alarm_update(&a, 3.0) == 0);
	CHECK(alarm_update(&a, 3.0) == 0);
	CHECK(alarm_update(&a, 3.0) == 2);
	for (int i = 0; i < 10; i++) /* close to the limit */
		CHECK(alarm_update(&a, i % 2 ? 2.6 : 2.9) == 0);
	CHECK(alarm_update(&a, 5.0) == 0);
	CHECK(alarm_update(&a, NAN) == 0);
	CHECK(alarm_update(&a, 6.0) == 0);
	CHECK(alarm_update(&a, 7.0) == 1);
	CHECK(a.level == 3);
	CHECK(alarm_update(&a, 1.0) == 0);
	CHECK(alarm_update(&a, 2.0) == 0);
	CHECK(alarm_update(&a, 1.0) == -2); /* to the higher of the levels seen */
	CHECK(a.level == 1);
}

int main(void)
{
#define TEST(name) {#name, name}
	static const struct {
		const char *name;
		void (*run)(void);
	} tests[] = {
		TEST(fourier_transform),
		TEST(velocity_of_a_sine),
		TEST(severity_ignores_other_frequencies),
		TEST(bearing_frequencies),
		TEST(finds_the_damaged_part),
		TEST(sound_bearing_gives_no_line),
		TEST(alarm_needs_confirmation_and_hysteresis),
	};

	for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
		int before = failures;

		current = tests[i].name;
		tests[i].run();
		if (failures == before)
			printf("ok   %s\n", current);
	}
	return failures != 0;
}
