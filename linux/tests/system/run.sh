#!/bin/sh
# Starts an installed Raspberry Pi OS with its original kernel in QEMU, connects
# the model of the sensor, and checks driver, service and MQTT together.
#
#   linux/tests/system/run.sh [ROOT]
#
# ROOT is an arm64 system (default: the running one) with make, gcc and:
#   iis3dwb-dkms mcmd mosquitto mosquitto-clients systemd-sysv udev
#   linux-image-rpi-v8 linux-headers-rpi-v8
# Needs root, qemu-system-aarch64, cpio and rsync, and dtc in ROOT.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
root="${1:-/}"
out="${OUT:-$here/../../../build/system-tests}"
system="$out/root"

version=$(basename "$(ls -d "${root%/}"/usr/lib/modules/*rpi-v8 | sort -V | tail -1)")
modules="usr/lib/modules/$version"
echo "Kernel $version"

# The model, for the original kernel. Its headers contain absolute paths.
mkdir -p "$system" "${root%/}/tmp/mcm-model"
cp "$here/../model/iis3dwb_model.c" "$here/../model/Kbuild" "${root%/}/tmp/mcm-model/"
chroot "$root" make -s -C "/usr/src/linux-headers-$version" M=/tmp/mcm-model modules

# Without documentation, compilers and unneeded modules it fits into the memory.
rsync -ax --delete --delete-excluded \
	--exclude='/proc/*' --exclude='/sys/*' --exclude='/dev/*' --exclude='/run/*' \
	--exclude='/tmp/*' --exclude=/build --exclude=/home --exclude=/root --exclude=/boot \
	--exclude='/__w' --exclude='*.deb' --exclude=/usr/src --exclude=/usr/include \
	--exclude=/usr/share/doc --exclude=/usr/share/man --exclude=/usr/share/locale \
	--exclude='/usr/share/cmake*' --exclude=/usr/share/perl --exclude=/usr/share/qemu \
	--exclude=/usr/lib/gcc --exclude=/usr/libexec/gcc --exclude='*.a' \
	--exclude=/usr/lib/python3 --exclude='/usr/lib/python3.*' --exclude=/usr/lib/llvm* \
	--exclude='/usr/bin/qemu-*' --exclude='/usr/bin/aarch64-linux-gnu-*' \
	--exclude=/usr/bin/cmake --exclude=/usr/bin/ctest --exclude=/usr/bin/cpack \
	--exclude=/usr/lib/modules --exclude=/var/cache --exclude=/var/lib/apt \
	"${root%/}/" "$system/"
mkdir -p "$system/$modules/updates/dkms"
(cd "$root" && find "$modules" -name 'modules.*' -o -path '*/updates/*.ko*' \
	-o -path '*/kernel/drivers/iio/*.ko*' -o -path '*/kernel/drivers/base/regmap/*.ko*' |
	cpio -pdm --quiet "$(realpath "$system")")
mkdir -p "$system/opt/model"
cp "${root%/}/tmp/mcm-model/iis3dwb_model.ko" "$here/../model/model.sh" \
	"$here/../model/model.dtso" "$system/opt/model/"
depmod -b "$system" "$version"

# Broker on the same system; the checks start after the service.
sed -i 's/^#host = .*/host = 127.0.0.1/; s/^#port = .*/port = 1883/' "$system/etc/mcmd.conf"
rm -f "$system/usr/sbin/policy-rc.d"
: > "$system/etc/machine-id"
install -m 0755 "$here/checks.sh" "$system/usr/local/bin/mcm-checks"
cat > "$system/etc/systemd/system/mcm-checks.service" <<END
[Unit]
After=multi-user.target
[Service]
Type=oneshot
ExecStart=/usr/local/bin/mcm-checks
StandardOutput=tty
StandardError=tty
TTYPath=/dev/console
END
ln -sf /dev/null "$system/etc/systemd/system/serial-getty@ttyAMA0.service"
mkdir -p "$system/etc/systemd/system/multi-user.target.wants"
ln -sf ../mcm-checks.service "$system/etc/systemd/system/multi-user.target.wants/"
(cd "$system" && find . | cpio -o -H newc --owner=0:0 --quiet | gzip -1) > "$out/system.gz"

timeout "${TIMEOUT:-600}" qemu-system-aarch64 -M virt,gic-version=2 -cpu cortex-a72 -smp 4 \
	-m 3072 -nographic -nic none -no-reboot \
	-kernel "${root%/}/boot/vmlinuz-$version" -initrd "$out/system.gz" \
	-append "console=ttyAMA0 rdinit=/sbin/init loglevel=3 systemd.show_status=0" \
	</dev/null > "$out/log.txt" 2>&1 || true
tr -d '\r' < "$out/log.txt" | grep -E '^(ok  |FAIL|  |RESULT)'
grep -q '^RESULT PASS' "$out/log.txt"
