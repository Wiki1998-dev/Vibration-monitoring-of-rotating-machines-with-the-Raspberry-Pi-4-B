/* SPDX-License-Identifier: MIT */
/*
 * Condition of a machine from its vibration
 *
 * Severity: RMS velocity between 10 and 1000 Hz, the quantity of ISO 20816.
 * It shows unbalance, misalignment and looseness.
 *
 * Bearings: a defect gives a short impact every time a rolling element passes
 * it. The impacts make the housing ring at high frequencies, long before the
 * severity rises. The envelope of a high frequency band shows how often they
 * occur, and the rate tells which part of the bearing is damaged.
 */
#ifndef ANALYSIS_H
#define ANALYSIS_H

#include <stdbool.h>
#include <stddef.h>

#define AXES 3
#define WINDOW 32768u /* samples, 1.2 s at 26.7 kHz */

enum bearing_part { BEARING_OUTER, BEARING_INNER, BEARING_BALL, BEARING_CAGE, BEARING_PARTS };

struct bearing {
	int balls; /* 0: unknown bearing, no diagnosis */
	double ball_diameter;
	double pitch_diameter; /* in the same unit */
	double contact_angle;  /* degrees */
};

struct axis_result {
	double velocity_rms; /* mm/s, 10 to 1000 Hz */
	double accel_rms;    /* m/s^2, without the constant part */
	double accel_peak;
	double kurtosis; /* 3 for noise, higher with impacts */
	/*
	 * Line of the defect in the envelope spectrum relative to the noise
	 * around it: median of the first three harmonics. About 1 to 3
	 * for a sound bearing.
	 */
	double bearing[BEARING_PARTS];
};

struct analysis;

/* `band` is the frequency range for the envelope in Hz. */
struct analysis *analysis_new(const struct bearing *bearing, const double band[2]);
void analysis_free(struct analysis *analysis);

/* `samples` holds WINDOW values in m/s^2 taken at `rate` Hz. */
void analysis_run(struct analysis *analysis, const float *samples, double rate, double shaft_hz,
		  struct axis_result *result);

double bearing_frequency(const struct bearing *bearing, enum bearing_part part, double shaft_hz);
const char *bearing_part_name(enum bearing_part part);

#endif
