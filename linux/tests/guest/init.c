// SPDX-License-Identifier: GPL-2.0-only
/*
 * Test of the driver iis3dwb, runs as the first process of a virtual machine. Every
 * test ends with a look at the kernel log: a report of KASAN, lockdep or any
 * other checker is a failure.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/klog.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define IIO "/sys/bus/iio/devices/iio:device0/"
#define MODEL "/sys/module/iis3dwb_model/parameters/"
#define DRIVER "/sys/bus/spi/drivers/iis3dwb/"
#define RATE 26667.0

static jmp_buf failed;

__attribute__((noreturn, format(printf, 2, 3))) static void fail(int line, const char *format, ...)
{
	va_list args;

	printf("  line %d: ", line);
	va_start(args, format);
	vprintf(format, args);
	va_end(args);
	printf("\n");
	longjmp(failed, 1);
}
#define CHECK(condition) do { if (!(condition)) fail(__LINE__, "%s", #condition); } while (0)
#define CHECK_NEAR(value, expected, limit) do {						\
	double v_ = (value), e_ = (expected);						\
	if (v_ < e_ - (limit) || v_ > e_ + (limit))					\
		fail(__LINE__, "%s is %f, expected %f", #value, v_, e_);		\
} while (0)

/* Returns 0 or a negative error number. */
static int put(const char *path, const char *text)
{
	int fd = open(path, O_WRONLY), ret = 0;

	if (fd < 0)
		return -errno;
	if (write(fd, text, strlen(text)) < 0)
		ret = -errno;
	close(fd);
	return ret;
}

static int get(const char *path, char *text, size_t size)
{
	int fd = open(path, O_RDONLY), ret;

	if (fd < 0)
		return -errno;
	ret = read(fd, text, size - 1);
	if (ret < 0)
		ret = -errno;
	text[ret > 0 ? ret : 0] = '\0';
	close(fd);
	return ret;
}

static double number(const char *path)
{
	char text[64];
	int ret = get(path, text, sizeof(text));

	if (ret < 0)
		fail(__LINE__, "%s: %s", path, strerror(-ret));
	return atof(text);
}

static void sleep_ms(int ms)
{
	usleep(ms * 1000);
}

static bool wait_for(const char *path, bool present)
{
	for (int i = 0; i < 300; i++) {
		if ((access(path, F_OK) == 0) == present)
			return true;
		sleep_ms(10);
	}
	return false;
}

static double statistic(const char *name)
{
	char text[256], *line;

	CHECK(get("/sys/kernel/debug/iio/iio:device0/statistics", text, sizeof(text)) > 0);
	line = strstr(text, name);
	CHECK(line);
	return atof(line + strlen(name));
}

/* ---- Buffer ------------------------------------------------------------- */

struct sample {
	int16_t x, y, z, padding;
	int64_t time;
};

#define MAX_SAMPLES 200000
static struct sample samples[MAX_SAMPLES];
static int device = -1;

static int start(void)
{
	CHECK(put(IIO "scan_elements/in_accel_x_en", "1") == 0);
	CHECK(put(IIO "scan_elements/in_accel_y_en", "1") == 0);
	CHECK(put(IIO "scan_elements/in_accel_z_en", "1") == 0);
	CHECK(put(IIO "scan_elements/in_timestamp_en", "1") == 0);
	CHECK(put(IIO "buffer/length", "16384") == 0);
	CHECK(put(IIO "current_timestamp_clock", "monotonic\n") == 0);
	device = open("/dev/iio:device0", O_RDONLY | O_NONBLOCK);
	CHECK(device >= 0);
	return put(IIO "buffer/enable", "1");
}

static int stop(void)
{
	int ret = put(IIO "buffer/enable", "0");

	if (device >= 0)
		close(device);
	device = -1;
	return ret;
}

static int receive(int count)
{
	int have = 0;

	while (have < count) {
		struct pollfd p = { .fd = device, .events = POLLIN };
		ssize_t n;

		CHECK(poll(&p, 1, 3000) == 1);
		n = read(device, &samples[have], (count - have) * sizeof(samples[0]));
		if (n < 0 && errno == EAGAIN)
			continue;
		if (n < 0)
			fail(__LINE__, "read: %s", strerror(errno));
		have += n / sizeof(samples[0]);
	}
	return have;
}

static void check_continuous(int from, int to)
{
	for (int i = from + 1; i < to; i++) {
		if ((int16_t)(samples[i].y - samples[i - 1].y) != 1)
			fail(__LINE__, "sample %d: number %d after %d", i, samples[i].y,
			     samples[i - 1].y);
		if (samples[i].time <= samples[i - 1].time)
			fail(__LINE__, "sample %d: time goes back", i);
	}
}

/* ---- Tests -------------------------------------------------------------- */

static void appears_with_its_attributes(void)
{
	char name[64];

	CHECK(get(IIO "name", name, sizeof(name)) > 0);
	CHECK(strcmp(name, "iis3dwb\n") == 0);
	CHECK_NEAR(number(IIO "sampling_frequency"), RATE, 0.001);
	CHECK_NEAR(number(IIO "buffer/hwfifo_enabled"), 1, 0);
	CHECK_NEAR(number(IIO "buffer/hwfifo_watermark_min"), 32, 0);
	CHECK_NEAR(number(IIO "buffer/hwfifo_watermark_max"), 128, 0);
}

static double sensor_register(const char *address)
{
	CHECK(put("/sys/kernel/debug/iio/iio:device0/direct_reg_access", address) == 0);
	char text[32];

	CHECK(get("/sys/kernel/debug/iio/iio:device0/direct_reg_access", text, sizeof(text)) > 0);
	return strtol(text, NULL, 0);
}

static void reads_single_values(void)
{
	CHECK_NEAR(number(IIO "in_accel_z_raw") * number(IIO "in_accel_scale"), 9.80665, 0.01);
	CHECK_NEAR((number(IIO "in_temp_raw") + number(IIO "in_temp_offset")) *
		   number(IIO "in_temp_scale"), 35000, 0.1);
	CHECK_NEAR(sensor_register("0x10"), 0, 0);	/* and is off again */
}

/* The z axis shows 1 g in every range. */
static void changes_the_range(void)
{
	static const char *const scales[] = {
		"0.000598206", "0.001196411", "0.002392823", "0.004785645",
	};
	char list[128], text[16];

	CHECK(get(IIO "in_accel_scale_available", list, sizeof(list)) > 0);
	CHECK(strcmp(list, "0.000598206 0.001196411 0.002392823 0.004785645\n") == 0);
	for (int i = 0; i < 4; i++) {
		CHECK(put(IIO "in_accel_scale", scales[i]) == 0);
		CHECK_NEAR(number(IIO "in_accel_scale"), atof(scales[i]), 1e-12);
		CHECK_NEAR(number(IIO "in_accel_z_raw") * atof(scales[i]), 9.80665, 0.01);
	}
	CHECK(put(IIO "in_accel_scale", "0.1") == -EINVAL);
	CHECK(start() == 0);
	CHECK(put(IIO "in_accel_scale", "0.000598206") == -EBUSY);
	CHECK(get(IIO "in_accel_x_raw", text, sizeof(text)) == -EBUSY);
	CHECK(stop() == 0);
}

static void streams_without_gaps(void)
{
	int n = 180000;

	CHECK(start() == 0);
	receive(n);
	CHECK_NEAR(number(IIO "in_temp_raw"), 2560, 0);	/* works while streaming */
	CHECK(stop() == 0);
	check_continuous(0, n);
	for (int i = 0; i < n; i++)	/* also none from before the turn-on time */
		CHECK(samples[i].z == 2049);
	CHECK_NEAR(statistic("errors "), 0, 0);
	CHECK_NEAR(statistic("overruns "), 0, 0);
}

/* Largest error of the time stamps in ns. The y axis is the number of the sample. */
static double time_error(int from, int to, double true_rate)
{
	double power_time = number(MODEL "power_time_ns"), worst = 0;
	/* The first sample is among the first 65536 after the sensor is switched on. */
	int64_t sample_number = (uint16_t)samples[0].y;

	for (int i = 0; i < to; i++, sample_number++) {
		double error = samples[i].time - power_time - (sample_number + 1) * 1e9 / true_rate;

		if (i >= from && fabs(error) > fabs(worst))
			worst = error;
	}
	return worst;
}

static void time_stamps_are_exact(void)
{
	int n = 180000;

	/* The sensor is 3 % fast and says so: exact from the start. */
	CHECK(put(MODEL "rate_ppm", "30000") == 0);
	CHECK(put(MODEL "freq_fine", "20") == 0);
	CHECK(start() == 0);
	CHECK_NEAR(number(IIO "sampling_frequency"), RATE * 1.03, 0.001);
	receive(n);
	CHECK_NEAR(statistic("period_ns "), 1e9 / (RATE * 1.03), 4);
	CHECK(stop() == 0);
	check_continuous(0, n);
	printf("  calibrated:   %4.0f us, after 3 s %4.0f us\n",
	       fabs(time_error(0, n, RATE * 1.03)) / 1e3,
	       fabs(time_error(n / 2, n, RATE * 1.03)) / 1e3);
	CHECK_NEAR(time_error(0, n, RATE * 1.03), 0, 200e3);

	/* It is 1 % fast and does not know: exact after some seconds. */
	CHECK(put(MODEL "rate_ppm", "10000") == 0);
	CHECK(put(MODEL "freq_fine", "0") == 0);
	CHECK(start() == 0);
	receive(n);
	CHECK(stop() == 0);
	check_continuous(0, n);
	printf("  uncalibrated: %4.0f us, after 3 s %4.0f us\n",
	       fabs(time_error(0, n, RATE * 1.01)) / 1e3,
	       fabs(time_error(n / 2, n, RATE * 1.01)) / 1e3);
	CHECK_NEAR(time_error(n / 2, n, RATE * 1.01), 0, 200e3);
}

/* Exactly one gap, and everything around it is continuous. Returns its length in s. */
static double single_gap(int n)
{
	int gap = 0;

	for (int i = 1; i < n; i++) {
		if ((int16_t)(samples[i].y - samples[i - 1].y) != 1) {
			CHECK(gap == 0);
			gap = i;
		}
	}
	CHECK(gap > 0);
	check_continuous(0, gap);
	check_continuous(gap, n);
	/* The time shows the same gap as the numbers of the samples. */
	CHECK_NEAR((samples[gap].time - samples[gap - 1].time) * 1e-9,
		   (uint16_t)(samples[gap].y - samples[gap - 1].y) / RATE, 0.001);
	return (samples[gap].time - samples[gap - 1].time) * 1e-9;
}

static void an_overrun_is_counted_and_visible(void)
{
	double before = statistic("overruns ");

	CHECK(start() == 0);
	receive(20010);
	CHECK(put(MODEL "stall_ms", "40") == 0);
	receive(60000);
	CHECK(stop() == 0);
	CHECK_NEAR(statistic("overruns ") - before, 1, 0);
	CHECK(single_gap(39000) > 0.019);
}

static void failed_transfers_do_not_stop_the_stream(void)
{
	double before = statistic("errors ");

	CHECK(start() == 0);
	receive(20010);
	CHECK(put(MODEL "fail_transfers", "1") == 0);
	receive(60000);
	CHECK(stop() == 0);
	CHECK(statistic("errors ") - before <= 1);
	single_gap(39000);

	CHECK(start() == 0);
	receive(1000);
	CHECK(put(MODEL "fail_transfers", "20") == 0);
	sleep_ms(500);
	receive(60000);
	CHECK(stop() == 0);
}

static void damaged_data_is_never_delivered(void)
{
	double before = statistic("errors ");

	CHECK(start() == 0);
	receive(1000);
	CHECK(put(MODEL "bad_tags", "10") == 0);
	receive(100000);
	CHECK(stop() == 0);
	CHECK_NEAR(statistic("errors ") - before, 10, 0);
	for (int i = 0; i < 100000; i++)
		CHECK(samples[i].z == 2049);
}

/* A broken data wire while the interrupt is still connected */
static void a_loose_wire_does_not_block_the_system(void)
{
	static const char *const values[] = { "0", "255" };

	for (int i = 0; i < 2; i++) {
		double before;

		CHECK(start() == 0);
		receive(5000);
		CHECK(put(MODEL "stuck", values[i]) == 0);
		sleep_ms(100);
		before = statistic("errors ");
		sleep_ms(1000);
		CHECK(statistic("errors ") - before <= 110);	/* no storm */
		CHECK(statistic("errors ") - before >= 1);
		CHECK(put(MODEL "stuck", "-1") == 0);
		sleep_ms(50);
		while (read(device, samples, sizeof(samples)) > 0)
			;
		receive(5000);					/* and goes on */
		check_continuous(0, 5000);
		CHECK(stop() == 0);
	}
}

static void a_sensor_that_lost_its_supply_can_be_started_again(void)
{
	double before;

	CHECK(put(IIO "in_accel_scale", "0.002392823") == 0);
	CHECK(start() == 0);
	receive(5000);
	CHECK(put(MODEL "glitch", "1") == 0);
	sleep_ms(200);
	before = statistic("samples ");
	sleep_ms(200);
	CHECK_NEAR(statistic("samples "), before, 0);
	CHECK(stop() == 0);
	CHECK(start() == 0);
	receive(5000);
	check_continuous(0, 5000);
	CHECK(samples[0].z == 4098);	/* with the same range */
	CHECK(stop() == 0);
	CHECK(put(IIO "in_accel_scale", "0.004785645") == 0);
}

static void a_failed_start_leaves_the_buffer_off(void)
{
	char text[16];

	CHECK(put(MODEL "stuck", "255") == 0);
	CHECK(start() == -ENXIO);
	close(device);
	CHECK_NEAR(number(IIO "buffer/enable"), 0, 0);
	CHECK(get(IIO "in_accel_x_raw", text, sizeof(text)) == -ENXIO);
	CHECK(put(MODEL "stuck", "-1") == 0);
	for (int i = 1; i <= 3; i++) {
		CHECK(put(MODEL "fail_transfers", "1") == 0);
		CHECK(start() == -EIO);
		close(device);
		CHECK_NEAR(number(MODEL "fail_transfers"), 0, 0);
	}
	CHECK(start() == 0);
	receive(1000);
	check_continuous(0, 1000);
	CHECK(stop() == 0);
}

static void another_chip_is_refused(void)
{
	CHECK(put(DRIVER "unbind", "spi0.0") == 0);
	CHECK(wait_for(IIO "name", false));
	CHECK(put(MODEL "identity", "107") == 0);
	CHECK(put(DRIVER "bind", "spi0.0") != 0);
	CHECK(access(IIO "name", F_OK) != 0);
	CHECK(put(MODEL "identity", "123") == 0);
	CHECK(put(DRIVER "bind", "spi0.0") == 0);
	CHECK(wait_for(IIO "scan_elements/in_accel_x_en", true));
}

static void delivers_a_single_axis(void)
{
	int16_t values[500];
	int have = 0;

	CHECK(start() == 0);
	CHECK(stop() == 0);
	CHECK(put(IIO "scan_elements/in_accel_x_en", "0") == 0);
	CHECK(put(IIO "scan_elements/in_accel_y_en", "0") == 0);
	CHECK(put(IIO "scan_elements/in_timestamp_en", "0") == 0);
	device = open("/dev/iio:device0", O_RDONLY);
	CHECK(put(IIO "buffer/enable", "1") == 0);
	while (have < (int)sizeof(values)) {
		ssize_t n = read(device, (char *)values + have, sizeof(values) - have);

		CHECK(n > 0);
		have += n;
	}
	CHECK(stop() == 0);
	for (int i = 0; i < 500; i++)
		CHECK(values[i] == 2049);
}

static void the_watermark_follows_the_buffer(void)
{
	static const struct {
		const char *wanted;
		int used;
	} cases[] = { { "1", 32 }, { "50", 50 }, { "5000", 128 } };

	for (int i = 0; i < 3; i++) {
		CHECK(put(IIO "buffer/length", "16384") == 0);
		CHECK(put(IIO "buffer/watermark", cases[i].wanted) == 0);
		CHECK(start() == 0);
		CHECK_NEAR(number(IIO "buffer/hwfifo_watermark"), cases[i].used, 0);
		CHECK_NEAR(sensor_register("0x07"), cases[i].used, 0);
		receive(20000);
		CHECK(stop() == 0);
		check_continuous(0, 20000);
	}
	CHECK(put(IIO "buffer/watermark", "1") == 0);
}

static volatile bool busy;

static void *read_values(void *unused)
{
	char text[64];

	while (busy) {
		get(IIO "in_accel_x_raw", text, sizeof(text));
		get(IIO "in_temp_raw", text, sizeof(text));
		put(IIO "in_accel_scale", "0.004785645");
		get("/sys/kernel/debug/iio/iio:device0/statistics", text, sizeof(text));
	}
	return unused;
}

static void survives_parallel_use_and_unbinding(void)
{
	pthread_t threads[2];

	busy = true;
	for (int i = 0; i < 2; i++)
		CHECK(pthread_create(&threads[i], NULL, read_values, NULL) == 0);
	for (int i = 0; i < 15; i++) {
		int ret = start();

		if (ret == 0) {
			receive(500);
			sleep_ms(i);
		}
		CHECK(put(DRIVER "unbind", "spi0.0") == 0);
		close(device);
		CHECK(wait_for(IIO "name", false));
		CHECK(put(DRIVER "bind", "spi0.0") == 0);
		CHECK(wait_for(IIO "scan_elements/in_accel_x_en", true));
	}
	busy = false;
	for (int i = 0; i < 2; i++)
		pthread_join(threads[i], NULL);
}

static void *unbind_later(void *unused)
{
	sleep_ms(300);
	put(DRIVER "unbind", "spi0.0");
	return unused;
}

static void a_removed_sensor_ends_the_reader(void)
{
	pthread_t thread;
	int result;

	CHECK(start() == 0);
	CHECK(pthread_create(&thread, NULL, unbind_later, NULL) == 0);
	for (;;) {
		struct pollfd p = { .fd = device, .events = POLLIN };

		/*
		 * poll() of an IIO device that has gone reports nothing, only
		 * read() does. Programs must not wait without a time limit.
		 */
		poll(&p, 1, 200);
		if (read(device, samples, sizeof(samples)) < 0 && errno != EAGAIN)
			break;
	}
	result = errno;
	pthread_join(thread, NULL);
	CHECK(result == ENODEV);
	CHECK(wait_for(IIO "name", false));
	close(device);		/* after the device has gone */
	device = -1;
	CHECK(put(DRIVER "bind", "spi0.0") == 0);
	CHECK(wait_for(IIO "scan_elements/in_accel_x_en", true));
}

static int module(const char *path, bool load)
{
	if (load) {
		int fd = open(path, O_RDONLY);
		int ret = syscall(SYS_finit_module, fd, "", 0) ? -errno : 0;

		close(fd);
		return ret;
	}
	return syscall(SYS_delete_module, path, O_NONBLOCK) ? -errno : 0;
}

static void can_be_unloaded_and_loaded(void)
{
	for (int i = 0; i < 5; i++) {
		CHECK(start() == 0);
		receive(200);
		close(device);
		device = -1;
		CHECK(module("iis3dwb", false) == 0);
		CHECK(wait_for(IIO "name", false));
		CHECK(module("/iis3dwb.ko", true) == 0);
		CHECK(wait_for(IIO "scan_elements/in_accel_x_en", true));
	}
}

/* ---- The monitoring service on top of the driver -------------------------- */

static FILE *service_output;

/* Waits for a line that begins with `kind` and returns the text after `key`. */
static double service_line(const char *kind, const char *key, const char **found)
{
	static char line[2048];

	for (;;) {
		struct pollfd p = { .fd = fileno(service_output), .events = POLLIN };
		char *value;

		/* Without a buffer in stdio, poll() sees every line. */
		if (poll(&p, 1, 30000) != 1 || !fgets(line, sizeof(line), service_output))
			break;
		value = strstr(line, key);
		if (!strncmp(line, kind, strlen(kind)) && value) {
			if (found)
				*found = line;
			return atof(value + strlen(key));
		}
	}
	fail(__LINE__, "no message %s with %s", kind, key);
}

static void the_service_works_on_the_driver(void)
{
	const char *line;
	int ends[2], status;
	pid_t pid;

	CHECK(pipe(ends) == 0);
	pid = fork();
	CHECK(pid >= 0);
	if (pid == 0) {
		dup2(ends[1], 1);
		close(ends[0]);
		close(ends[1]);
		execl("/mcmd", "mcmd", "-c", "/mcmd.conf", NULL);
		_exit(127);
	}
	close(ends[1]);
	service_output = fdopen(ends[0], "r");
	setvbuf(service_output, NULL, _IONBF, 0);

	service_line("status", "\"state\":\"running\"", NULL);
	service_line("event", "\"to\":\"D\"", NULL);	/* after two windows */
	/* 1000 digits peak at 50 Hz: 4.7856 / (2 pi 50) / sqrt(2) = 10.77 mm/s */
	CHECK_NEAR(service_line("condition", "\"velocity_rms_mm_s\":[", &line), 10.77, 0.6);
	CHECK(strstr(line, "\"temperature_c\":35.0"));

	/* The sensor loses its supply: the service notices it and starts it again. */
	CHECK(put(MODEL "glitch", "1") == 0);
	service_line("status", "\"state\":\"no_data\"", NULL);
	service_line("status", "\"state\":\"running\"", NULL);
	service_line("condition", "\"velocity_rms_mm_s\":[", NULL);

	kill(pid, SIGTERM);
	service_line("status", "\"state\":\"stopped\"", NULL);
	CHECK(waitpid(pid, &status, 0) == pid);
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
	fclose(service_output);
	CHECK_NEAR(number(IIO "buffer/enable"), 0, 0);
}

/* As in the user manual: the data of the device in a file, evaluated later */
static void a_recording_can_be_evaluated(void)
{
	static char data[4096];
	const char *line;
	int ends[2], file, status;
	size_t have = 0;
	pid_t pid;

	CHECK(put(IIO "in_accel_scale", "0.004785645") == 0);
	CHECK(start() == 0);
	close(device);
	device = open("/dev/iio:device0", O_RDONLY);	/* waits, like cat */
	file = open("/recording.bin", O_CREAT | O_TRUNC | O_WRONLY, 0600);
	CHECK(device >= 0 && file >= 0);
	while (have < 4 * 32768 * sizeof(struct sample)) {
		ssize_t n = read(device, data, sizeof(data));

		CHECK(n > 0 && write(file, data, n) == n);
		have += n;
	}
	close(file);
	CHECK(stop() == 0);

	CHECK(pipe(ends) == 0);
	pid = fork();
	CHECK(pid >= 0);
	if (pid == 0) {
		dup2(ends[1], 1);
		close(ends[0]);
		close(ends[1]);
		execl("/mcmd", "mcmd", "-c", "/mcmd.conf", "-r", "/recording.bin", NULL);
		_exit(127);
	}
	close(ends[1]);
	service_output = fdopen(ends[0], "r");
	setvbuf(service_output, NULL, _IONBF, 0);
	service_line("condition", "\"velocity_rms_mm_s\":[", NULL);
	service_line("condition", "\"velocity_rms_mm_s\":[", NULL);
	CHECK_NEAR(service_line("condition", "\"velocity_rms_mm_s\":[", &line), 10.77, 0.6);
	service_line("status", "\"state\":\"stopped\"", NULL);
	CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
	fclose(service_output);
	unlink("/recording.bin");
}

/* ---- Runner ------------------------------------------------------------- */

static bool kernel_log_is_clean(void)
{
	static const char *const bad[] = {
		"BUG:", "WARNING:", "violation:", "KASAN", "INFO: possible", "INFO: task", "Oops", "refcount_t",
		"suspicious", "unreferenced", "DEBUG_LOCKS_WARN_ON",
	};
	static char log[1 << 20];
	int n = klogctl(4 /* read and clear */, log, sizeof(log) - 1);
	bool clean = true;

	log[n > 0 ? n : 0] = '\0';
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		char *found = strstr(log, bad[i]);

		if (found) {
			printf("  kernel: %.1500s\n", found);
			clean = false;
			break;
		}
	}
	return clean;
}

int main(void)
{
#define TEST(name) { #name, name }
	static const struct {
		const char *name;
		void (*run)(void);
	} tests[] = {
		TEST(appears_with_its_attributes),
		TEST(reads_single_values),
		TEST(changes_the_range),
		TEST(streams_without_gaps),
		TEST(time_stamps_are_exact),
		TEST(an_overrun_is_counted_and_visible),
		TEST(failed_transfers_do_not_stop_the_stream),
		TEST(damaged_data_is_never_delivered),
		TEST(a_loose_wire_does_not_block_the_system),
		TEST(a_sensor_that_lost_its_supply_can_be_started_again),
		TEST(a_failed_start_leaves_the_buffer_off),
		TEST(another_chip_is_refused),
		TEST(delivers_a_single_axis),
		TEST(the_watermark_follows_the_buffer),
		TEST(survives_parallel_use_and_unbinding),
		TEST(a_removed_sensor_ends_the_reader),
		TEST(can_be_unloaded_and_loaded),
		TEST(the_service_works_on_the_driver),
		TEST(a_recording_can_be_evaluated),
	};
	const int count = sizeof(tests) / sizeof(tests[0]);
	volatile int failures = 0;

	setvbuf(stdout, NULL, _IOLBF, 0);
	mkdir("/proc", 0755);
	mkdir("/sys", 0755);
	mount("proc", "/proc", "proc", 0, NULL);
	mount("sysfs", "/sys", "sysfs", 0, NULL);
	mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
	mount("debugfs", "/sys/kernel/debug", "debugfs", 0, NULL);

	if (module("/iis3dwb_model.ko", true) || module("/iis3dwb.ko", true))
		printf("cannot load the modules: %s\n", strerror(errno));
	wait_for(IIO "name", true);

	for (volatile int i = 0; i < count; i++) {
		volatile bool ok = false;

		if (setjmp(failed) == 0) {
			tests[i].run();
			ok = true;
		} else {
			static const char *const faults[][2] = {
				{ "stuck", "-1" }, { "fail_transfers", "0" }, { "bad_tags", "0" },
				{ "stall_ms", "0" }, { "identity", "123" },
			};
			char path[96];

			busy = false;
			for (int k = 0; k < 5; k++) {
				snprintf(path, sizeof(path), MODEL "%s", faults[k][0]);
				put(path, faults[k][1]);
			}
			put(DRIVER "bind", "spi0.0");
			sleep_ms(200);
			stop();
		}
		put(MODEL "rate_ppm", "0");
		put(MODEL "freq_fine", "0");
		/* The driver has used the sensor as the datasheet demands. */
		if (number(MODEL "violations") > 0) {
			ok = false;
			put(MODEL "violations", "0");
		}
		if (!kernel_log_is_clean())
			ok = false;
		printf("%s %s\n", ok ? "ok  " : "FAIL", tests[i].name);
		failures += !ok;
	}
	printf("RESULT %s: %d of %d failed\n", failures ? "FAIL" : "PASS", failures, count);
	fflush(stdout);
	sleep_ms(200);
	reboot(RB_POWER_OFF);
	return 0;
}
