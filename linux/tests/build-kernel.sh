#!/bin/sh
# Builds the test kernel: build-kernel.sh SOURCE OUTPUT
set -eu
here=$(cd "$(dirname "$0")" && pwd)
source=$(realpath "$1")
mkdir -p "$2"
output=$(realpath "$2")
export ARCH=arm64 CROSS_COMPILE="${CROSS_COMPILE:-aarch64-linux-gnu-}"

cd "$source"
make -s O="$output" allnoconfig
./scripts/kconfig/merge_config.sh -m -O "$output" "$output/.config" "$here/kernel.config" > /dev/null
make -s O="$output" olddefconfig
for option in KASAN PROVE_LOCKING IIO_KFIFO_BUF REGMAP_SPI REGULATOR FUTEX DEBUG_FS; do
	grep -q "^CONFIG_$option=y" "$output/.config" || { echo "CONFIG_$option is missing" >&2; exit 1; }
done
make -s O="$output" -j"$(nproc)" Image modules
