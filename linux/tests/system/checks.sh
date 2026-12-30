#!/bin/sh
# Runs inside the virtual machine, started by run.sh.
device=/sys/bus/iio/devices/iio:device0
model=/opt/model/model.sh
parameters=/sys/module/iis3dwb_model/parameters
export MODEL_KO=/opt/model/iis3dwb_model.ko
failed=0

check() {	# name, then a command
	name=$1
	shift
	if "$@"; then
		echo "ok   $name"
	else
		echo "FAIL $name"
		failed=$((failed + 1))
	fi
}

statistic() {
	awk -v name="$1" '$1 == name { print $2 }' /sys/kernel/debug/iio/iio:device0/statistics
}

wait_for() {	# seconds, command
	seconds=$1
	shift
	while ! "$@"; do
		seconds=$((seconds - 1))
		[ "$seconds" -gt 0 ] || return 1
		sleep 1
	done
}

messages() {	# topic, number of messages
	mosquitto_sub -h 127.0.0.1 -t "machines/pump-1/$1" -C "$2" -W 30
}

# The amplitude of the model at 50 Hz gives 10.77 mm/s on the x axis.
severity_is_right() {
	messages condition 1 | sed 's/.*"velocity_rms_mm_s":\[\([0-9.]*\),.*/\1/' |
		awk '$1 > 10.7 && $1 < 10.85 { ok = 1 } END { exit !ok }'
}

state() {
	messages status 1 | sed 's/.*"state":"\([a-z_]*\)".*/\1/'
}
is_state() {
	[ "$(state)" = "$1" ]
}

is_zone() {
	messages condition 1 | grep -q "\"zone\":\"$1\""
}

# The virtual machine runs in real time: on a busy PC samples may be lost.
stream_runs() {
	overruns=$(statistic overruns)
	samples=$(statistic samples)
	sleep 20
	samples=$(($(statistic samples) - samples))
	echo
	echo "  $samples samples, $(($(statistic overruns) - overruns)) overruns in 20 s"
	[ "$samples" -gt 400000 ] && [ "$(statistic errors)" = 0 ]
}

echo
echo "  $(. /etc/os-release && echo "$PRETTY_NAME"), Linux $(uname -r)"
check "the service runs without a sensor" wait_for 30 systemctl -q is-active mcmd
check "and says so" wait_for 30 is_state no_data
check "the driver is loaded by itself" $model start
check "and has found the sensor" test "$(cat $device/name)" = iis3dwb
check "the broker receives its state" wait_for 30 is_state running
sleep 15	# until the start of the system is over
check "the samples arrive" stream_runs
check "a sound machine is in zone A" is_zone A
$model vibration 10.77
check "strong vibration raises an alarm" sh -c \
	"mosquitto_sub -h 127.0.0.1 -t 'machines/pump-1/event' -C 1 -W 30 | grep -q '\"to\":\"D\"'"
check "the severity is right" severity_is_right

$model vibration 1.0
$model bearing on
check "a damaged bearing raises an alarm" wait_for 40 sh -c \
	"journalctl -u mcmd --no-pager | grep -q 'outer_race.*\"to\":\"alarm\"'"
check "but no other part of the bearing" sh -c \
	"! journalctl -u mcmd --no-pager | grep -E '\"(inner_race|ball|cage)\".*\"to\":\"(warning|alarm)\"'"
check "and the severity is back in zone A" wait_for 20 is_zone A
$model bearing off
$model vibration 10.77

$model fault supply
# This state lasts only a second, so it is looked up in the log.
check "a sensor without supply is reported" wait_for 30 sh -c \
	"journalctl -u mcmd --no-pager | grep -q 'no data from the sensor'"
check "and started again" wait_for 30 is_state running

kill -9 "$(pidof mcmd)"
check "the service is restarted after a crash" sh -c \
	"sleep 5; systemctl -q is-active mcmd && [ \$(systemctl show -P NRestarts mcmd) = 1 ]"
check "and measures again" severity_is_right
check "nothing was denied to the service" sh -c \
	"! journalctl -u mcmd --no-pager | grep -iE 'denied|not permitted|seccomp'"
check "the sensor was used correctly" test "$(cat $parameters/violations)" = 0
$model report 10 | sed 's/^/  /'
check "the model can be removed" sh -c \
	"$model stop && ! test -e $device && ! test -d $parameters"
check "which the service reports" wait_for 15 is_state no_data

echo "  $(systemd-analyze security --no-pager mcmd | tail -1 | sed 's/[^a-zA-Z0-9.: ]//g')"
[ "$failed" = 0 ] && echo "RESULT PASS" || echo "RESULT FAIL: $failed"
sleep 1
systemctl poweroff --force
