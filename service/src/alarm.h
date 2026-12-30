/* SPDX-License-Identifier: MIT */
#ifndef ALARM_H
#define ALARM_H

/*
 * Classifies a value by rising limits. A new level is accepted only after it
 * has been seen `confirm` times in a row; to go down, the value must also be
 * 10 % below the limit. This keeps a value near a limit, or a single impact,
 * from causing a series of alarms.
 */
#define ALARM_LIMITS 3

struct alarm {
	double limit[ALARM_LIMITS];
	int levels; /* used limits */
	int confirm;
	int level; /* 0: below the first limit */
	int candidate;
	int seen;
};

void alarm_init(struct alarm *alarm, const double *limits, int count, int confirm);

/* Returns the change of the level: positive, negative or 0. */
int alarm_update(struct alarm *alarm, double value);

#endif
