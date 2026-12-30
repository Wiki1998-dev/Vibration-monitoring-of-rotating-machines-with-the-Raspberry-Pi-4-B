SUMMARY = "Driver for the vibration sensor IIS3DWB"
LICENSE = "GPL-2.0-only"
LIC_FILES_CHKSUM = "file://${COREBASE}/meta/files/common-licenses/GPL-2.0-only;md5=801f80980d171dd6425610833a22dbe6"

inherit module

FILESEXTRAPATHS:prepend := "${MCM_SOURCE}/linux:"
SRC_URI = "file://driver"
S = "${UNPACKDIR}/driver"

EXTRA_OEMAKE += "KDIR=${STAGING_KERNEL_DIR}"

COMPATIBLE_MACHINE = "(rpi)"
