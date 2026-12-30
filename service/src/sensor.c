// SPDX-License-Identifier: MIT
#include "sensor.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SYSFS "/sys/bus/iio/devices"
#define NAME "iis3dwb"
#define KERNEL_BUFFER "32768" /* samples, more than a second */
#define WAKE_UP "2048" /* samples; wakes the service 13 times per second */

_Static_assert(sizeof(struct sensor_sample) == 16, "layout of the IIO buffer");

static int attribute(const struct sensor *s, const char *name, char *path, size_t size)
{
	int n = snprintf(path, size, SYSFS "/iio:device%d/%s", s->number, name);

	return n > 0 && (size_t)n < size ? 0 : -1;
}

static int read_attribute(const struct sensor *s, const char *name, char *value, size_t size)
{
	char path[128];
	ssize_t n;
	int fd;

	if (attribute(s, name, path, sizeof(path)) || (fd = open(path, O_RDONLY | O_CLOEXEC)) < 0)
		return -1;
	n = read(fd, value, size - 1);
	close(fd);
	if (n <= 0)
		return -1;
	value[n] = '\0';
	value[strcspn(value, "\n")] = '\0';
	return 0;
}

static int read_number(const struct sensor *s, const char *name, double *value)
{
	char text[64], *end;

	if (read_attribute(s, name, text, sizeof(text)))
		return -1;
	*value = strtod(text, &end);
	return end == text ? -1 : 0;
}

static int write_attribute(struct sensor *s, const char *name, const char *value)
{
	char path[128];
	int fd, saved = 0;

	if (attribute(s, name, path, sizeof(path)))
		return -1;
	fd = open(path, O_WRONLY | O_CLOEXEC);
	if (fd < 0 || write(fd, value, strlen(value)) < 0)
		saved = errno;
	if (fd >= 0)
		close(fd);
	if (saved) {
		snprintf(s->error, sizeof(s->error), "%s: %s", name, strerror(saved));
		return -1;
	}
	return 0;
}

static int find_device(struct sensor *s)
{
	DIR *directory = opendir(SYSFS);
	struct dirent *entry;
	int found = -1;

	if (!directory)
		return -1;
	while (found < 0 && (entry = readdir(directory))) {
		char name[64];

		if (sscanf(entry->d_name, "iio:device%d", &s->number) == 1 &&
		    !read_attribute(s, "name", name, sizeof(name)) && !strcmp(name, NAME))
			found = s->number;
	}
	closedir(directory);
	s->number = found;
	return found < 0 ? -1 : 0;
}

int sensor_open(struct sensor *s)
{
	static const char *const settings[][2] = {
		{"buffer/enable", "0"}, /* may still run after a crash of the service */
		{"in_accel_scale", "0.004785645"}, /* 16 g */
		{"current_timestamp_clock", "monotonic"},
		{"scan_elements/in_accel_x_en", "1"},
		{"scan_elements/in_accel_y_en", "1"},
		{"scan_elements/in_accel_z_en", "1"},
		{"scan_elements/in_timestamp_en", "1"},
		{"buffer/length", KERNEL_BUFFER},
		{"buffer/watermark", WAKE_UP},
	};
	char text[32];

	*s = (struct sensor){.fd = -1, .number = -1};
	if (find_device(s)) {
		snprintf(s->error, sizeof(s->error), "no IIO device '" NAME "'");
		return -1;
	}
	for (size_t i = 0; i < sizeof(settings) / sizeof(settings[0]); i++)
		if (write_attribute(s, settings[i][0], settings[i][1]))
			return -1;
	if (read_number(s, "in_accel_scale", &s->scale)) {
		snprintf(s->error, sizeof(s->error), "cannot read the scale");
		return -1;
	}
	snprintf(text, sizeof(text), "/dev/iio:device%d", s->number);
	s->fd = open(text, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (s->fd < 0) {
		snprintf(s->error, sizeof(s->error), "%s: %s", text, strerror(errno));
		return -1;
	}
	if (write_attribute(s, "buffer/enable", "1")) {
		close(s->fd);
		s->fd = -1;
		return -1;
	}
	return 0;
}

int sensor_replay(struct sensor *s, const char *path)
{
	*s = (struct sensor){.number = -1, .scale = 0.004785645};
	s->fd = open(path, O_RDONLY | O_CLOEXEC);
	if (s->fd < 0) {
		snprintf(s->error, sizeof(s->error), "%s: %s", path, strerror(errno));
		return -1;
	}
	return 0;
}

int sensor_read(struct sensor *s, struct sensor_sample *samples, int count)
{
	struct pollfd p = {.fd = s->fd, .events = POLLIN};
	ssize_t n;

	/* poll() says nothing when an IIO device has gone, read() does. */
	poll(&p, 1, 1000);
	n = read(s->fd, samples, (size_t)count * sizeof(*samples));
	if (n < 0 && (errno == EAGAIN || errno == EINTR))
		return 0;
	if (n < 0) {
		snprintf(s->error, sizeof(s->error), "read: %s", strerror(errno));
		return -1;
	}
	if (n == 0 && s->number < 0) {
		snprintf(s->error, sizeof(s->error), "end of the recording");
		return -1;
	}
	return (int)((size_t)n / sizeof(*samples));
}

double sensor_temperature(const struct sensor *s)
{
	double raw, offset, scale;

	if (s->number < 0 || read_number(s, "in_temp_raw", &raw) ||
	    read_number(s, "in_temp_offset", &offset) || read_number(s, "in_temp_scale", &scale))
		return NAN;
	return (raw + offset) * scale / 1000.0;
}

void sensor_close(struct sensor *s)
{
	if (s->number >= 0 && s->fd >= 0)
		write_attribute(s, "buffer/enable", "0");
	if (s->fd >= 0)
		close(s->fd);
	s->fd = -1;
}
