/* SPDX-License-Identifier: MIT */
#ifndef CONFIG_H
#define CONFIG_H

#include "analysis.h"

struct config {
	char machine[64];
	double shaft_rpm;
	double velocity_limits[3]; /* mm/s, zones A/B, B/C, C/D */
	struct bearing bearing;
	double envelope_band[2];  /* Hz */
	double bearing_limits[2]; /* warning, alarm */
	int confirm;              /* windows until a change is accepted */
	char mqtt_host[128];      /* empty: no MQTT */
	int mqtt_port;
	char mqtt_topic[128];
	char mqtt_username[64];
	char mqtt_password_file[256];
	char mqtt_ca_file[256]; /* empty: no TLS */
};

/* Returns 0, or -1 after writing the reason with file and line to stderr. */
int config_load(struct config *config, const char *path);

#endif
