// SPDX-License-Identifier: MIT
#include "alarm.h"

#include <math.h>
#include <string.h>

#define HYSTERESIS 0.9

void alarm_init(struct alarm *alarm, const double *limits, int count, int confirm)
{
	memset(alarm, 0, sizeof(*alarm));
	alarm->levels = count < ALARM_LIMITS ? count : ALARM_LIMITS;
	alarm->confirm = confirm < 1 ? 1 : confirm;
	memcpy(alarm->limit, limits, (size_t)alarm->levels * sizeof(*limits));
}

int alarm_update(struct alarm *alarm, double value)
{
	int level = 0, old = alarm->level;

	if (!isfinite(value))
		return 0;
	for (int i = 0; i < alarm->levels; i++) {
		double limit = alarm->limit[i] * (i < alarm->level ? HYSTERESIS : 1.0);

		if (value > limit)
			level = i + 1;
	}
	if (level == alarm->level) {
		alarm->seen = 0;
		return 0;
	}
	/* A value that keeps moving in one direction counts as well; the level
	   reached is the one that all of the last values agree on. */
	if (alarm->seen == 0 || (level > old) != (alarm->candidate > old)) {
		alarm->candidate = level;
		alarm->seen = 0;
	} else if (level > old ? level < alarm->candidate : level > alarm->candidate) {
		alarm->candidate = level;
	}
	if (++alarm->seen < alarm->confirm)
		return 0;
	alarm->level = alarm->candidate;
	alarm->seen = 0;
	return alarm->level - old;
}
