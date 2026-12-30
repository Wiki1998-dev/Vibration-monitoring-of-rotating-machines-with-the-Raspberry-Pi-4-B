// SPDX-License-Identifier: MIT
#include "config.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum type { TEXT, INTEGER, NUMBERS };

struct key {
	const char *section, *name;
	enum type type;
	size_t offset;
	size_t size; /* of a text, or the count of numbers */
	double min, max;
};

#define TEXT_KEY(section, name, member) \
	{section, name, TEXT, offsetof(struct config, member), sizeof(((struct config *)0)->member), 0, 0}
#define NUMBER_KEY(section, name, member, count, min, max) \
	{section, name, NUMBERS, offsetof(struct config, member), count, min, max}
#define INTEGER_KEY(section, name, member, min, max) \
	{section, name, INTEGER, offsetof(struct config, member), 1, min, max}

static const struct key keys[] = {
	TEXT_KEY("machine", "name", machine),
	NUMBER_KEY("machine", "shaft_rpm", shaft_rpm, 1, 0, 100000),
	NUMBER_KEY("machine", "velocity_limits", velocity_limits, 3, 0.01, 1000),
	INTEGER_KEY("machine", "confirm", confirm, 1, 1000),
	INTEGER_KEY("bearing", "balls", bearing.balls, 0, 200),
	NUMBER_KEY("bearing", "ball_diameter", bearing.ball_diameter, 1, 0.01, 1000),
	NUMBER_KEY("bearing", "pitch_diameter", bearing.pitch_diameter, 1, 0.01, 10000),
	NUMBER_KEY("bearing", "contact_angle", bearing.contact_angle, 1, 0, 60),
	NUMBER_KEY("bearing", "envelope_band", envelope_band, 2, 100, 13000),
	NUMBER_KEY("bearing", "limits", bearing_limits, 2, 1, 1000),
	TEXT_KEY("mqtt", "host", mqtt_host),
	INTEGER_KEY("mqtt", "port", mqtt_port, 1, 65535),
	TEXT_KEY("mqtt", "topic", mqtt_topic),
	TEXT_KEY("mqtt", "username", mqtt_username),
	TEXT_KEY("mqtt", "password_file", mqtt_password_file),
	TEXT_KEY("mqtt", "ca_file", mqtt_ca_file),
};

static char *trim(char *text)
{
	char *end;

	while (isspace((unsigned char)*text))
		text++;
	end = text + strlen(text);
	while (end > text && isspace((unsigned char)end[-1]))
		*--end = '\0';
	return text;
}

static const char *store(struct config *config, const struct key *key, char *value)
{
	char *target = (char *)config + key->offset;

	if (key->type == TEXT) {
		if (strlen(value) >= key->size)
			return "the text is too long";
		for (const char *p = value; *p; p++)
			if (iscntrl((unsigned char)*p) || *p == '"' || *p == '\\')
				return "quotes, backslashes and control characters are not allowed";
		strcpy(target, value);
		return NULL;
	}
	for (size_t i = 0; i < key->size; i++) {
		char *end;
		double number;

		errno = 0;
		number = strtod(value, &end);
		if (end == value || errno || !isfinite(number))
			return "a number is missing or invalid";
		if (number < key->min || number > key->max)
			return "the number is out of range";
		if (key->type == INTEGER) {
			if (number != floor(number))
				return "an integer is needed";
			*(int *)(void *)target = (int)number;
		} else {
			((double *)(void *)target)[i] = number;
		}
		while (isspace((unsigned char)*end))
			end++;
		if (i + 1 < key->size && *end++ != ',')
			return "more numbers are needed, separated by commas";
		value = end;
	}
	return *value ? "unexpected text after the value" : NULL;
}

static const char *check(const struct config *c)
{
	if (!(c->velocity_limits[0] < c->velocity_limits[1] &&
	      c->velocity_limits[1] < c->velocity_limits[2]))
		return "velocity_limits must increase";
	if (c->bearing_limits[0] >= c->bearing_limits[1])
		return "the limits of the bearing must increase";
	if (c->envelope_band[0] >= c->envelope_band[1])
		return "envelope_band must increase";
	if (c->bearing.balls > 0 && c->bearing.ball_diameter >= c->bearing.pitch_diameter)
		return "ball_diameter must be smaller than pitch_diameter";
	if (c->machine[0] == '\0' || strpbrk(c->machine, "/+#"))
		return "the name of the machine is empty or contains / + #";
	if (c->mqtt_username[0] && !c->mqtt_ca_file[0])
		return "a user name needs ca_file: the password would be sent unprotected";
	return NULL;
}

int config_load(struct config *config, const char *path)
{
	char text[512], section[32] = "";
	const char *error = NULL;
	int line = 0;
	FILE *file;

	*config = (struct config){
		.machine = "machine",
		.velocity_limits = {1.4, 2.8, 4.5},
		.bearing = {0, 1.0, 5.0, 0.0},
		.envelope_band = {2000.0, 6000.0},
		.bearing_limits = {5.0, 10.0},
		.confirm = 5,
		.mqtt_port = 1883,
		.mqtt_topic = "machines",
	};
	file = fopen(path, "r");
	if (!file) {
		fprintf(stderr, "%s: %s\n", path, strerror(errno));
		return -1;
	}
	while (!error && fgets(text, sizeof(text), file)) {
		char *start = trim(text), *value;
		size_t length = strlen(start), i;

		line++;
		if (*start == '\0' || *start == '#' || *start == ';')
			continue;
		if (*start == '[') {
			if (start[length - 1] != ']' || length - 2 >= sizeof(section)) {
				error = "invalid section";
				break;
			}
			memcpy(section, start + 1, length - 2);
			section[length - 2] = '\0';
			continue;
		}
		value = strchr(start, '=');
		if (!value) {
			error = "'name = value' expected";
			break;
		}
		*value++ = '\0';
		start = trim(start);
		for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
			if (!strcmp(keys[i].section, section) && !strcmp(keys[i].name, start))
				break;
		error = i < sizeof(keys) / sizeof(keys[0]) ? store(config, &keys[i], trim(value))
							   : "unknown setting";
	}
	fclose(file);
	if (error) {
		fprintf(stderr, "%s:%d: %s\n", path, line, error);
		return -1;
	}
	error = check(config);
	if (error) {
		fprintf(stderr, "%s: %s\n", path, error);
		return -1;
	}
	return 0;
}
