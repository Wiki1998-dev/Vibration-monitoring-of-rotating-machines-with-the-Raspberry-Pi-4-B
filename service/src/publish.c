// SPDX-License-Identifier: MIT
#include "publish.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#ifdef WITH_MQTT
#include <mosquitto.h>
#include <stdatomic.h>

#define KEEPALIVE_S 30
#define RETRY_S 5
/* The library keeps messages until the broker returns, without a limit. */
#define MAX_WAITING 1000

static struct mosquitto *client;
static char prefix[256];
static atomic_int waiting;
static atomic_bool connected_once;

static void on_connect(struct mosquitto *mosquitto, void *unused, int code)
{
	char topic[300];

	(void)unused;
	if (code) {
		fprintf(stderr, "mqtt: %s\n", mosquitto_connack_string(code));
		return;
	}
	atomic_store(&connected_once, true);
	fprintf(stderr, "mqtt: connected\n");
	snprintf(topic, sizeof(topic), "%s/online", prefix);
	atomic_fetch_add(&waiting, 1);
	mosquitto_publish(mosquitto, NULL, topic, 4, "true", 1, true);
}

static void on_disconnect(struct mosquitto *mosquitto, void *unused, int code)
{
	(void)mosquitto;
	(void)unused;
	if (code)
		fprintf(stderr, "mqtt: connection lost, trying again\n");
}

/* Sent, or for quality of service 1 acknowledged */
static void on_publish(struct mosquitto *mosquitto, void *unused, int id)
{
	(void)mosquitto;
	(void)unused;
	(void)id;
	atomic_fetch_sub(&waiting, 1);
}

static int set_password(const struct config *config)
{
	char password[256];
	FILE *file = fopen(config->mqtt_password_file, "r");

	if (!file || !fgets(password, sizeof(password), file)) {
		fprintf(stderr, "mqtt: cannot read %s\n", config->mqtt_password_file);
		if (file)
			fclose(file);
		return -1;
	}
	fclose(file);
	password[strcspn(password, "\r\n")] = '\0';
	return mosquitto_username_pw_set(client, config->mqtt_username, password) ? -1 : 0;
}

int publish_start(const struct config *config)
{
	char topic[300];
	int ret;

	if (!config->mqtt_host[0])
		return 0;
	snprintf(prefix, sizeof(prefix), "%s/%s", config->mqtt_topic, config->machine);
	mosquitto_lib_init();
	client = mosquitto_new(NULL, true, NULL);
	if (!client)
		return -1;
	if (config->mqtt_username[0] && set_password(config))
		return -1;
	if (config->mqtt_ca_file[0]) {
		ret = mosquitto_tls_set(client, config->mqtt_ca_file, NULL, NULL, NULL, NULL);
		if (ret) {
			fprintf(stderr, "mqtt: %s: %s\n", config->mqtt_ca_file, mosquitto_strerror(ret));
			return -1;
		}
	}
	/* The broker sends this if the monitor disappears. */
	snprintf(topic, sizeof(topic), "%s/online", prefix);
	mosquitto_will_set(client, topic, 5, "false", 1, true);
	mosquitto_connect_callback_set(client, on_connect);
	mosquitto_disconnect_callback_set(client, on_disconnect);
	mosquitto_publish_callback_set(client, on_publish);
	mosquitto_reconnect_delay_set(client, 1, 30, false);
	ret = mosquitto_connect_async(client, config->mqtt_host, config->mqtt_port, KEEPALIVE_S);
	if (ret && ret != MOSQ_ERR_ERRNO && ret != MOSQ_ERR_EAI) {
		fprintf(stderr, "mqtt: %s\n", mosquitto_strerror(ret));
		return -1;
	}
	return mosquitto_loop_start(client) ? -1 : 0;
}

void publish_poll(void)
{
	static time_t last;
	struct timespec now;

	if (!client || atomic_load(&connected_once))
		return;
	clock_gettime(CLOCK_MONOTONIC, &now);
	if (last == 0)
		last = now.tv_sec;
	if (now.tv_sec - last < RETRY_S)
		return;
	last = now.tv_sec;
	mosquitto_reconnect_async(client);
}

static void publish_mqtt(const char *name, const char *json, bool keep)
{
	char topic[300];

	if (!client)
		return;
	if (atomic_load(&waiting) >= MAX_WAITING)
		return;
	snprintf(topic, sizeof(topic), "%s/%s", prefix, name);
	atomic_fetch_add(&waiting, 1);
	if (mosquitto_publish(client, NULL, topic, (int)strlen(json), json, keep ? 1 : 0, keep))
		atomic_fetch_sub(&waiting, 1);
}

void publish_stop(void)
{
	char topic[300];

	if (!client)
		return;
	snprintf(topic, sizeof(topic), "%s/online", prefix);
	mosquitto_publish(client, NULL, topic, 5, "false", 1, true);
	mosquitto_disconnect(client);
	mosquitto_loop_stop(client, false);
	mosquitto_destroy(client);
	mosquitto_lib_cleanup();
	client = NULL;
}
#else
int publish_start(const struct config *config)
{
	if (!config->mqtt_host[0])
		return 0;
	fprintf(stderr, "mqtt: this program was built without MQTT\n");
	return -1;
}

static void publish_mqtt(const char *name, const char *json, bool keep)
{
	(void)name;
	(void)json;
	(void)keep;
}

void publish_poll(void)
{
}

void publish_stop(void)
{
}
#endif

void publish(const char *name, const char *json, bool keep)
{
	printf("%s %s\n", name, json);
	fflush(stdout);
	publish_mqtt(name, json, keep);
}
