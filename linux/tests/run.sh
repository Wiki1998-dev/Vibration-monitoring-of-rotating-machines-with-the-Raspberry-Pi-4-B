#!/bin/sh
# Builds the driver for the test kernel and runs all tests in QEMU.
#   KERNEL_BUILD=/path/to/build linux/tests/run.sh
set -eu

here=$(cd "$(dirname "$0")" && pwd)
: "${KERNEL_BUILD:?set it to the build directory of the kernel}"
export ARCH=arm64 CROSS_COMPILE="${CROSS_COMPILE:-aarch64-linux-gnu-}"
out="${OUT:-$here/../../build/linux-tests}"
root="$out/root"

rm -rf "$root"
mkdir -p "$root/dev"
for module in "$here/../driver" "$here/model"; do
	make -s -C "$KERNEL_BUILD" M="$module" ${KERNEL_WARNINGS:+W=$KERNEL_WARNINGS} modules
	cp "$module"/*.ko "$root/"
done
"${CROSS_COMPILE}gcc" -std=gnu11 -O2 -Wall -Wextra -static -pthread \
	-o "$root/init" "$here/guest/init.c" -lm
"${CROSS_COMPILE}gcc" -std=gnu11 -O2 -mcpu=cortex-a72 -static \
	-o "$root/mcmd" "$here"/../../service/src/*.c -lm
printf '[machine]\nname = test\nconfirm = 2\n' > "$root/mcmd.conf"
(cd "$root" && find . | cpio -o -H newc --owner=0:0 2>/dev/null | gzip -1) > "$out/initramfs.gz"

machine="-M virt,gic-version=2 -cpu cortex-a72 -smp 4 -m 1024 -nographic -nic none"
dtc -@ -q -I dts -O dtb -o "$out/model.dtbo" "$here/model/model.dtso"
# shellcheck disable=SC2086
qemu-system-aarch64 $machine -machine dumpdtb="$out/virt.dtb" 2>/dev/null
fdtoverlay -i "$out/virt.dtb" -o "$out/machine.dtb" "$out/model.dtbo"

# Time counts instructions, so that the result does not depend on the load of the PC.
# shellcheck disable=SC2086
timeout "${TIMEOUT:-1500}" qemu-system-aarch64 $machine -dtb "$out/machine.dtb" \
	-icount shift="${SHIFT:-0}",sleep=off -no-reboot \
	-kernel "$KERNEL_BUILD/arch/arm64/boot/Image" -initrd "$out/initramfs.gz" \
	-append "console=ttyAMA0 panic=-1 loglevel=${LOGLEVEL:-1} rdinit=/init" \
	</dev/null | tee "$out/log.txt"
grep -q '^RESULT PASS' "$out/log.txt"
