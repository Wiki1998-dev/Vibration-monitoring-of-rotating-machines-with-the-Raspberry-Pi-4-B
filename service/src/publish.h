/* SPDX-License-Identifier: MIT */
#ifndef PUBLISH_H
#define PUBLISH_H

#include <stdbool.h>

#include "config.h"

/*
 * Every message goes to the standard output, that is to the system log, and to
 * the MQTT topic <topic>/<machine>/<name> if a broker is configured. While the
 * broker cannot be reached, messages with `keep` wait in a queue; the
 * connection is restored in the background.
 */
int publish_start(const struct config *config);
void publish(const char *name, const char *json, bool keep);
/*
 * Call about every second. The library restores a connection by itself, but
 * only one that has been established before.
 */
void publish_poll(void);
void publish_stop(void);

#endif
