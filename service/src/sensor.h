/* SPDX-License-Identifier: MIT */
#ifndef SENSOR_H
#define SENSOR_H

#include <stdint.h>

/* One element of the IIO buffer: three axes and the time stamp */
struct sensor_sample {
	int16_t axis[3];
	int16_t padding;
	int64_t time; /* ns, CLOCK_MONOTONIC */
};

struct sensor {
	int fd;
	int number; /* of the IIO device, -1 for a recording */
	double scale; /* m/s^2 per digit */
	char error[160];
};

/* Finds the IIO device, sets it up and starts it. 0, or -1 with `error` set. */
int sensor_open(struct sensor *sensor);

/* Reads a recording of struct sensor_sample instead, taken in the 16 g range. */
int sensor_replay(struct sensor *sensor, const char *path);

/*
 * Waits up to a second. Returns the number of samples, 0 if none have come, or
 * -1 if the sensor has gone or the recording is over.
 */
int sensor_read(struct sensor *sensor, struct sensor_sample *samples, int count);

/* Degrees Celsius, NAN if unknown */
double sensor_temperature(const struct sensor *sensor);

void sensor_close(struct sensor *sensor);

#endif
