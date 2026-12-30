// SPDX-License-Identifier: MIT
/* mcmd: watches the vibration of a machine and reports its condition */
#define _GNU_SOURCE
#include <errno.h>
#include <getopt.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "alarm.h"
#include "analysis.h"
#include "config.h"
#include "publish.h"
#include "sensor.h"

#define READ_SAMPLES 4096
#define SILENCE_S 5 /* without data the sensor is started again */

struct monitor {
	struct config config;
	struct analysis *analysis;
	struct alarm severity;
	struct alarm bearing[BEARING_PARTS];
	float axis[AXES][WINDOW];
	size_t filled;
	int64_t first_time, last_time;
	unsigned long gaps;
};

static volatile sig_atomic_t stopping;

static void on_signal(int number)
{
	(void)number;
	stopping = 1;
}

/* Message to systemd, see sd_notify(3) */
static void notify(const char *state)
{
	const char *path = getenv("NOTIFY_SOCKET");
	struct sockaddr_un address = {.sun_family = AF_UNIX};
	size_t length;
	int fd;

	if (!path || !*path || (length = strlen(path)) >= sizeof(address.sun_path))
		return;
	memcpy(address.sun_path, path, length);
	if (path[0] == '@')
		address.sun_path[0] = '\0';
	fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return;
	if (sendto(fd, state, strlen(state), MSG_NOSIGNAL, (struct sockaddr *)&address,
		   (socklen_t)(offsetof(struct sockaddr_un, sun_path) + length)) < 0)
		fprintf(stderr, "notify: %s\n", strerror(errno));
	close(fd);
}

/* ---- Messages ----------------------------------------------------------- */

struct text {
	char data[2048];
	size_t length;
};

__attribute__((format(printf, 2, 3))) static void add(struct text *t, const char *format, ...)
{
	va_list args;
	int n;

	va_start(args, format);
	n = vsnprintf(t->data + t->length, sizeof(t->data) - t->length, format, args);
	va_end(args);
	if (n > 0)
		t->length += (size_t)n;
	if (t->length >= sizeof(t->data))
		t->length = sizeof(t->data) - 1;
}

static void add_time(struct text *t)
{
	char text[32];
	time_t now = time(NULL);
	struct tm utc;

	gmtime_r(&now, &utc);
	strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%SZ", &utc);
	add(t, "{\"time\":\"%s\"", text);
}

static void add_axes(struct text *t, const char *name, const struct axis_result *r, size_t offset)
{
	add(t, ",\"%s\":[", name);
	for (int i = 0; i < AXES; i++)
		add(t, "%s%.3f", i ? "," : "",
		    *(const double *)(const void *)((const char *)&r[i] + offset));
	add(t, "]");
}

static void publish_event(const char *kind, const char *subject, const char *old, const char *new,
			  double value)
{
	struct text t = {.length = 0};

	add_time(&t);
	add(&t, ",\"kind\":\"%s\",\"subject\":\"%s\",\"from\":\"%s\",\"to\":\"%s\",\"value\":%.3f}",
	    kind, subject, old, new, value);
	publish("event", t.data, true);
}

static void publish_status(const char *state, const char *reason)
{
	struct text t = {.length = 0};

	add_time(&t);
	add(&t, ",\"state\":\"%s\",\"reason\":\"%s\"}", state, reason);
	publish("status", t.data, true);
}

/* ---- Evaluation --------------------------------------------------------- */

static const char *zone_name(int level)
{
	static const char *const names[] = {"A", "B", "C", "D"};

	return names[level];
}

static const char *bearing_state(int level)
{
	static const char *const names[] = {"good", "warning", "alarm"};

	return names[level];
}

static void evaluate(struct monitor *m, const struct sensor *sensor)
{
	double rate = (WINDOW - 1) * 1e9 / (double)(m->last_time - m->first_time);
	double temperature = sensor_temperature(sensor);
	struct axis_result r[AXES];
	double worst = 0.0;
	struct text t = {.length = 0};
	int old;

	for (int i = 0; i < AXES; i++) {
		analysis_run(m->analysis, m->axis[i], rate, m->config.shaft_rpm / 60.0, &r[i]);
		worst = fmax(worst, r[i].velocity_rms);
	}

	old = m->severity.level;
	if (alarm_update(&m->severity, worst))
		publish_event("severity", "machine", zone_name(old), zone_name(m->severity.level),
			      worst);

	add_time(&t);
	add(&t, ",\"zone\":\"%s\"", zone_name(m->severity.level));
	add_axes(&t, "velocity_rms_mm_s", r, offsetof(struct axis_result, velocity_rms));
	add_axes(&t, "acceleration_rms_m_s2", r, offsetof(struct axis_result, accel_rms));
	add_axes(&t, "acceleration_peak_m_s2", r, offsetof(struct axis_result, accel_peak));
	add_axes(&t, "kurtosis", r, offsetof(struct axis_result, kurtosis));
	if (m->config.bearing.balls > 0 && m->config.shaft_rpm > 0) {
		add(&t, ",\"bearing\":{");
		for (int part = 0; part < BEARING_PARTS; part++) {
			const char *name = bearing_part_name((enum bearing_part)part);
			double value = 0.0;

			for (int i = 0; i < AXES; i++)
				value = fmax(value, r[i].bearing[part]);
			old = m->bearing[part].level;
			if (alarm_update(&m->bearing[part], value))
				publish_event("bearing", name, bearing_state(old),
					      bearing_state(m->bearing[part].level), value);
			add(&t, "%s\"%s\":%.2f", part ? "," : "", name, value);
		}
		add(&t, "}");
	}
	if (isfinite(temperature))
		add(&t, ",\"temperature_c\":%.1f", temperature);
	add(&t, ",\"rate_hz\":%.1f,\"gaps\":%lu}", rate, m->gaps);
	publish("condition", t.data, false);
}

static void consume(struct monitor *m, const struct sensor *sensor,
		    const struct sensor_sample *samples, int count)
{
	for (int i = 0; i < count; i++) {
		const struct sensor_sample *s = &samples[i];

		/* A spectrum over a gap would show frequencies that do not exist. */
		if (m->filled > 0 && s->time - m->last_time > 1000000) {
			m->filled = 0;
			m->gaps++;
		}
		if (m->filled == 0)
			m->first_time = s->time;
		m->last_time = s->time;
		for (int axis = 0; axis < AXES; axis++)
			m->axis[axis][m->filled] = (float)(s->axis[axis] * sensor->scale);
		if (++m->filled == WINDOW) {
			evaluate(m, sensor);
			m->filled = 0;
		}
	}
}

/* Until the sensor fails or the program ends */
static void watch(struct monitor *m, struct sensor *sensor)
{
	static struct sensor_sample samples[READ_SAMPLES];
	int silent = 0;

	m->filled = 0;
	while (!stopping) {
		int n = sensor_read(sensor, samples, READ_SAMPLES);

		notify("WATCHDOG=1");
		publish_poll();
		if (n < 0)
			return;
		if (n == 0 && ++silent >= SILENCE_S) {
			snprintf(sensor->error, sizeof(sensor->error), "no data from the sensor");
			return;
		}
		if (n > 0)
			silent = 0;
		consume(m, sensor, samples, n);
	}
}

static int monitor_init(struct monitor *m)
{
	alarm_init(&m->severity, m->config.velocity_limits, 3, m->config.confirm);
	for (int i = 0; i < BEARING_PARTS; i++)
		alarm_init(&m->bearing[i], m->config.bearing_limits, 2, m->config.confirm);
	m->analysis = analysis_new(&m->config.bearing, m->config.envelope_band);
	return m->analysis ? 0 : -1;
}

int main(int argc, char **argv)
{
	static struct monitor m;
	const struct sigaction action = {.sa_handler = on_signal};
	const char *path = "/etc/mcmd.conf", *recording = NULL;
	char reason[160] = "";
	int option;

	while ((option = getopt(argc, argv, "c:r:")) != -1) {
		switch (option) {
		case 'c':
			path = optarg;
			break;
		case 'r':
			recording = optarg;
			break;
		default:
			fprintf(stderr, "usage: %s [-c config] [-r recording]\n", argv[0]);
			return 2;
		}
	}
	if (config_load(&m.config, path) || monitor_init(&m))
		return 1;
	sigaction(SIGINT, &action, NULL);
	sigaction(SIGTERM, &action, NULL);
	if (publish_start(&m.config))
		return 1;
	notify("READY=1");

	while (!stopping) {
		struct sensor sensor;
		int ret = recording ? sensor_replay(&sensor, recording) : sensor_open(&sensor);

		if (ret == 0) {
			publish_status("running", "");
			reason[0] = '\0';
			watch(&m, &sensor);
			sensor_close(&sensor);
		}
		if (stopping)
			break;
		/* Report every reason once, not every second. */
		if (strcmp(reason, sensor.error)) {
			snprintf(reason, sizeof(reason), "%s", sensor.error);
			publish_status("no_data", reason);
		}
		if (recording)
			break;
		notify("WATCHDOG=1");
		publish_poll();
		sleep(1);
	}
	publish_status("stopped", "");
	publish_stop();
	analysis_free(m.analysis);
	return 0;
}
