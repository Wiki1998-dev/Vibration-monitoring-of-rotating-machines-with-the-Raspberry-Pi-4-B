SUMMARY = "Device tree overlay of the vibration sensor"
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COREBASE}/meta/files/common-licenses/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"

inherit deploy

FILESEXTRAPATHS:prepend := "${MCM_SOURCE}/linux:"
SRC_URI = "file://overlay"
S = "${UNPACKDIR}/overlay"

# No compiler is needed, only dtc.
INHIBIT_DEFAULT_DEPS = "1"
DEPENDS = "dtc-native"
COMPATIBLE_MACHINE = "(rpi)"
PACKAGE_ARCH = "${MACHINE_ARCH}"

do_compile() {
    dtc -@ -I dts -O dtb -o ${B}/mcm.dtbo ${S}/mcm-overlay.dts
}
do_install[noexec] = "1"

# It belongs into the boot partition, not into the root file system.
do_deploy() {
    install -m 0644 ${B}/mcm.dtbo ${DEPLOYDIR}/
}
addtask deploy after do_compile before do_build
