// SPDX-License-Identifier: MIT
#include "analysis.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "dsp.h"

#define SEVERITY_LOW 10.0
#define SEVERITY_HIGH 1000.0
/* Rolling elements slip: the defect is up to 2 % away from the calculation. */
#define SLIP 0.02

struct analysis {
	struct bearing bearing;
	double band[2];
	struct fft *fft;
	float *window; /* Hann */
	double window_power;
	float complex *spectrum;
	float complex *envelope;
	float *sorted;
};

struct analysis *analysis_new(const struct bearing *bearing, const double band[2])
{
	struct analysis *a = calloc(1, sizeof(*a));

	if (!a)
		return NULL;
	a->bearing = *bearing;
	memcpy(a->band, band, sizeof(a->band));
	a->fft = fft_new(WINDOW);
	a->window = malloc(WINDOW * sizeof(*a->window));
	a->spectrum = malloc(WINDOW * sizeof(*a->spectrum));
	a->envelope = malloc(WINDOW * sizeof(*a->envelope));
	a->sorted = malloc(WINDOW * sizeof(*a->sorted));
	if (!a->fft || !a->window || !a->spectrum || !a->envelope || !a->sorted) {
		analysis_free(a);
		return NULL;
	}
	for (size_t i = 0; i < WINDOW; i++) {
		double w = 0.5 - 0.5 * cos(2.0 * M_PI * (double)i / WINDOW);

		a->window[i] = (float)w;
		a->window_power += w * w;
	}
	return a;
}

void analysis_free(struct analysis *a)
{
	if (!a)
		return;
	fft_free(a->fft);
	free(a->window);
	free(a->spectrum);
	free(a->envelope);
	free(a->sorted);
	free(a);
}

double bearing_frequency(const struct bearing *b, enum bearing_part part, double shaft_hz)
{
	double ratio = b->ball_diameter / b->pitch_diameter * cos(b->contact_angle * M_PI / 180.0);

	switch (part) {
	case BEARING_OUTER:
		return shaft_hz * b->balls / 2.0 * (1.0 - ratio);
	case BEARING_INNER:
		return shaft_hz * b->balls / 2.0 * (1.0 + ratio);
	case BEARING_BALL: /* a defect hits both races in every turn */
		return shaft_hz * b->pitch_diameter / b->ball_diameter * (1.0 - ratio * ratio);
	case BEARING_CAGE:
		return shaft_hz / 2.0 * (1.0 - ratio);
	case BEARING_PARTS:
	default:
		return 0.0;
	}
}

const char *bearing_part_name(enum bearing_part part)
{
	static const char *const names[BEARING_PARTS] = {"outer_race", "inner_race", "ball", "cage"};

	return (unsigned)part < BEARING_PARTS ? names[part] : "unknown";
}

static void time_domain(const float *samples, double mean, struct axis_result *r)
{
	double m2 = 0.0, m4 = 0.0, peak = 0.0;

	for (size_t i = 0; i < WINDOW; i++) {
		double d = samples[i] - mean, d2 = d * d;

		m2 += d2;
		m4 += d2 * d2;
		peak = fmax(peak, fabs(d));
	}
	m2 /= WINDOW;
	m4 /= WINDOW;
	r->accel_rms = sqrt(m2);
	r->accel_peak = peak;
	r->kurtosis = m2 > 0.0 ? m4 / (m2 * m2) : 0.0;
}

static double power(float complex x)
{
	double re = crealf(x), im = cimagf(x);

	return re * re + im * im;
}

/* Integration of the acceleration is a division by 2 pi f in the spectrum. */
static double velocity_rms(const struct analysis *a, double rate)
{
	double resolution = rate / WINDOW, sum = 0.0;

	for (size_t k = (size_t)ceil(SEVERITY_LOW / resolution);
	     k < WINDOW / 2 && (double)k * resolution <= SEVERITY_HIGH; k++) {
		double omega = 2.0 * M_PI * (double)k * resolution;

		sum += power(a->spectrum[k]) / (omega * omega);
	}
	return 1000.0 * sqrt(2.0 * sum / (WINDOW * a->window_power));
}

static int compare(const void *a, const void *b)
{
	float x = *(const float *)a, y = *(const float *)b;

	return (x > y) - (x < y);
}

/* Spectrum of the envelope, from the band of the spectrum of the signal */
static void envelope_spectrum(struct analysis *a, double rate)
{
	double resolution = rate / WINDOW, mean = 0.0;

	/* Without the negative frequencies the signal becomes complex, and its
	   magnitude is the envelope. */
	for (size_t k = 0; k < WINDOW; k++) {
		double f = (double)k * resolution;
		bool inside = k < WINDOW / 2 && f >= a->band[0] && f <= a->band[1];

		a->envelope[k] = inside ? 2.0f * a->spectrum[k] : 0.0f;
	}
	fft_inverse(a->fft, a->envelope);
	for (size_t i = 0; i < WINDOW; i++) {
		a->envelope[i] = cabsf(a->envelope[i]);
		mean += crealf(a->envelope[i]);
	}
	mean /= WINDOW;
	/* The signal already carries the Hann window: subtract its shape. */
	for (size_t i = 0; i < WINDOW; i++)
		a->envelope[i] = crealf(a->envelope[i]) - 2.0f * (float)mean * a->window[i];
	fft_forward(a->fft, a->envelope);
}

static double line_to_noise(struct analysis *a, double frequency, double rate)
{
	double resolution = rate / WINDOW;
	double slip = fmax(frequency * SLIP, 1.5 * resolution);
	double around = fmax(0.15 * frequency, 20.0 * resolution);
	size_t low = (size_t)fmax(2.0, floor((frequency - around) / resolution));
	size_t high = (size_t)ceil((frequency + around) / resolution);
	size_t count = 0;
	double line = 0.0, noise;

	if (high >= WINDOW / 2)
		return 1.0;
	for (size_t k = low; k <= high; k++) {
		float magnitude = (float)sqrt(power(a->envelope[k]));

		if (fabs((double)k * resolution - frequency) <= slip)
			line = fmax(line, magnitude);
		a->sorted[count++] = magnitude;
	}
	qsort(a->sorted, count, sizeof(a->sorted[0]), compare);
	noise = a->sorted[count / 2];
	return noise > 0.0 ? line / noise : 1.0;
}

void analysis_run(struct analysis *a, const float *samples, double rate, double shaft_hz,
		  struct axis_result *result)
{
	double mean = 0.0;

	memset(result, 0, sizeof(*result));
	for (size_t i = 0; i < WINDOW; i++)
		mean += samples[i];
	mean /= WINDOW;
	time_domain(samples, mean, result);

	for (size_t i = 0; i < WINDOW; i++)
		a->spectrum[i] = (samples[i] - (float)mean) * a->window[i];
	fft_forward(a->fft, a->spectrum);
	result->velocity_rms = velocity_rms(a, rate);

	if (a->bearing.balls <= 0 || shaft_hz <= 0.0)
		return;
	envelope_spectrum(a, rate);
	for (int part = 0; part < BEARING_PARTS; part++) {
		double f = bearing_frequency(&a->bearing, (enum bearing_part)part, shaft_hz);
		double h1 = line_to_noise(a, f, rate);
		double h2 = line_to_noise(a, 2.0 * f, rate);
		double h3 = line_to_noise(a, 3.0 * f, rate);

		/* Median: one harmonic may coincide with that of another part. */
		result->bearing[part] = fmax(fmin(h1, h2), fmin(fmax(h1, h2), h3));
	}
}
