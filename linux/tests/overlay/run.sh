#!/bin/sh
# Applies the overlay to the device tree of the Raspberry Pi 4 B with the tool of
# the Raspberry Pi and checks the result.
#   DTB=bcm2711-rpi-4-b.dtb DTMERGE=/path/to/dtmerge linux/tests/overlay/run.sh
set -eu

here=$(cd "$(dirname "$0")" && pwd)
: "${DTB:?set it to the device tree of the Raspberry Pi 4 B}"
out="${OUT:-$here/../../../build/overlay-tests}"
sensor=/soc/spi@7e204000/accelerometer@0
failed=0

mkdir -p "$out"
dtc -@ -I dts -O dtb -o "$out/mcm.dtbo" "$here/../../overlay/mcm-overlay.dts"

expect() {	# file node property type value
	found=$(fdtget -t "$4" "$1" "$2" "$3" 2>&1) || true
	if [ "$found" = "$5" ]; then
		echo "ok   $3 = $5"
	else
		echo "FAIL $3 is '$found', expected '$5'"
		failed=1
	fi
}

"${DTMERGE:-dtmerge}" "$DTB" "$out/default.dtb" "$out/mcm.dtbo"
expect "$out/default.dtb" /soc/spi@7e204000 status s okay
expect "$out/default.dtb" /soc/spi@7e204000/spidev@0 status s disabled
expect "$out/default.dtb" "$sensor" compatible s st,iis3dwb
expect "$out/default.dtb" "$sensor" spi-max-frequency u 10000000
expect "$out/default.dtb" "$sensor" interrupts u "25 4"
expect "$out/default.dtb" /soc/gpio@7e200000/mcm_int_pins brcm,pins u 25
expect "$out/default.dtb" /soc/gpio@7e200000/mcm_int_pins brcm,pull u 1

"${DTMERGE:-dtmerge}" "$DTB" "$out/changed.dtb" "$out/mcm.dtbo" int_pin=24 speed=5000000
expect "$out/changed.dtb" "$sensor" spi-max-frequency u 5000000
expect "$out/changed.dtb" "$sensor" interrupts u "24 4"
expect "$out/changed.dtb" /soc/gpio@7e200000/mcm_int_pins brcm,pins u 24
exit $failed
