SUMMARY = "Machine condition monitor"
DESCRIPTION = "Evaluates the vibration of a machine and reports its condition over MQTT"
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COREBASE}/meta/files/common-licenses/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"

inherit cmake pkgconfig systemd

FILESEXTRAPATHS:prepend := "${MCM_SOURCE}:"
SRC_URI = "file://service"
S = "${UNPACKDIR}/service"

DEPENDS = "mosquitto"
RDEPENDS:${PN} = "iis3dwb ca-certificates"

EXTRA_OECMAKE = "-DBUILD_TESTING=OFF"

do_install:append() {
    install -D -m 0644 ${S}/config/mcmd.service ${D}${systemd_system_unitdir}/mcmd.service
}

SYSTEMD_SERVICE:${PN} = "mcmd.service"
CONFFILES:${PN} = "${sysconfdir}/mcmd.conf"
