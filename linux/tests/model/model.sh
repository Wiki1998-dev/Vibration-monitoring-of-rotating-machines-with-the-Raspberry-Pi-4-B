#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
#
# Runs the monitor on a Raspberry Pi without a sensor. A model in the kernel takes
# the place of the sensor and its wires; driver and service are the real ones.
#
#   sudo linux/tests/model/model.sh start            machine in good condition
#   sudo linux/tests/model/model.sh vibration 3.0    severity in mm/s
#   sudo linux/tests/model/model.sh bearing on|off   damage of the outer race
#   sudo linux/tests/model/model.sh fault supply|wire|stall
#   sudo linux/tests/model/model.sh report [SECONDS] speed and load of the system
#   sudo linux/tests/model/model.sh stop
#
# "start" needs the packages iis3dwb-dkms and mcmd. MODEL_KO=file uses a module
# that has been built before.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
overlay=/sys/kernel/config/device-tree/overlays/iis3dwb-model
parameters=/sys/module/iis3dwb_model/parameters

fail() {
	echo "$*" >&2
	exit 1
}

device() {	# folder of the IIO device
	for name in /sys/bus/iio/devices/iio:device*/name; do
		if [ -e "$name" ] && [ "$(cat "$name")" = iis3dwb ]; then
			dirname "$name"
			return
		fi
	done
	return 1
}

statistic() {
	awk -v name="$1" '$1 == name { print $2 }' \
		"/sys/kernel/debug/iio/$(basename "$(device)")/statistics"
}

running() {
	[ -d "$parameters" ] || fail "The model is not running. Start it with: $0 start"
}

start() {
	! device > /dev/null || fail "There is a sensor or a model already."
	modinfo iis3dwb > /dev/null 2>&1 || fail "The driver is missing: install iis3dwb-dkms."

	work=$(mktemp -d)
	trap 'rm -rf "$work"' EXIT
	if [ -n "${MODEL_KO:-}" ]; then
		cp "$MODEL_KO" "$work/iis3dwb_model.ko"
	else
		cp "$here/iis3dwb_model.c" "$here/Kbuild" "$work/"
		echo "Building the model for Linux $(uname -r) ..."
		make -s -C "/lib/modules/$(uname -r)/build" M="$work" modules
	fi
	dtc -q -I dts -O dtb -o "$work/model.dtbo" "$here/model.dtso"

	# Noise of the real sensor: 75 ug/sqrt(Hz) up to 6 kHz are 12 digits RMS.
	insmod "$work/iis3dwb_model.ko" counter=0 noise=21
	vibration 1.0
	mountpoint -q /sys/kernel/config || mount -t configfs none /sys/kernel/config
	mkdir "$overlay"
	cat "$work/model.dtbo" > "$overlay/dtbo"
	if [ "$(cat "$overlay/status")" != applied ]; then
		stop
		fail "The kernel has not accepted the overlay. See: dmesg | tail"
	fi

	# udev loads the driver now.
	for _ in 1 2 3 4 5 6 7 8 9 10; do
		if device > /dev/null; then
			echo "The model runs. Watch the results with: journalctl -u mcmd -f"
			return
		fi
		sleep 1
	done
	stop
	fail "The driver has not found the model. See: dmesg | tail"
}

stop() {
	[ ! -d "$overlay" ] || rmdir "$overlay"
	[ ! -d "$parameters" ] || rmmod iis3dwb_model
}

# 1000 digits at 50 Hz are 10.77 mm/s.
vibration() {
	digits=$(awk -v v="$1" 'BEGIN { if (v !~ /^[0-9]+(\.[0-9]+)?$/ || v > 100) exit 1; printf "%d", v * 92.85 + 0.5 }') ||
		fail "The severity is a number from 0 to 100 mm/s."
	echo "$digits" > "$parameters/amplitude"
}

fault() {
	case "$1" in
	supply)	echo 1 > "$parameters/glitch" ;;
	stall)	echo 40 > "$parameters/stall_ms" ;;
	wire)	echo 0 > "$parameters/stuck"; sleep 3; echo -1 > "$parameters/stuck" ;;
	*)	fail "Faults: supply, wire, stall" ;;
	esac
}

run_time() {	# of a process in ns
	cut -d' ' -f1 "/proc/$1/schedstat"
}

snapshot() {	# time in s, counters of the driver, run times of thread and service in ns
	echo "$(cut -d' ' -f1 /proc/uptime) $(statistic samples) $(statistic overruns)" \
		"$(statistic errors) $(run_time "$thread") $(run_time "$service")"
}

report() {
	service=$(pidof mcmd) || fail "The service is not running."
	thread=$(ps -eo pid=,comm= | awk '/irq\/.*iis3dwb/ { print $1; exit }')
	[ -n "$thread" ] || fail "The driver is not reading. See: journalctl -u mcmd | tail"
	before=$(snapshot)
	echo "Measuring for $1 s ..."
	sleep "$1"
	after=$(snapshot)

	echo "board      $(tr -d '\0' < /proc/device-tree/model)"
	echo "system     $(. /etc/os-release && echo "$PRETTY_NAME"), Linux $(uname -r)"
	[ ! -d "$parameters" ] || echo "sensor     model, no hardware"
	echo "$before $after" | awk '{
		t = $7 - $1
		printf "samples    %d per second\n", ($8 - $2) / t
		printf "overruns   %d\nerrors     %d\n", $9 - $3, $10 - $4
		printf "driver     %.1f %% of one processor\n", ($11 - $5) / t / 1e7
		printf "service    %.1f %% of one processor\n", ($12 - $6) / t / 1e7 }'
	echo "load       $(cut -d' ' -f1-3 /proc/loadavg)"
	if command -v vcgencmd > /dev/null; then
		echo "core clock $(vcgencmd measure_clock core)"
		echo "chip       $(vcgencmd measure_temp), $(vcgencmd get_throttled)"
	fi
}

[ "$(id -u)" = 0 ] || fail "Please run this with sudo."
case "${1:-}" in
start)		start ;;
stop)		stop ;;
vibration)	running; vibration "${2:-}" ;;
bearing)	running
		case "${2:-}" in
		on)	echo 300 > "$parameters/impact" ;;
		off)	echo 0 > "$parameters/impact" ;;
		*)	fail "bearing on|off" ;;
		esac ;;
fault)		running; fault "${2:-}" ;;
report)		device > /dev/null || fail "There is no sensor and no model."
		report "${2:-60}" ;;
*)		sed -n '4,16s/^#\( \|$\)//p' "$0" ;;
esac
