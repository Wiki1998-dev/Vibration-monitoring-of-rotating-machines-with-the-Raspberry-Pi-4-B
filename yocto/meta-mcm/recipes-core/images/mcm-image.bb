SUMMARY = "Image of the machine condition monitor for the Raspberry Pi 4 B"
LICENSE = "MIT"

inherit core-image

COMPATIBLE_MACHINE = "raspberrypi4-64"

IMAGE_FEATURES += "ssh-server-openssh"
# shadow provides "passwd", to set the password at the first login.
IMAGE_INSTALL = "packagegroup-core-boot shadow mcmd iis3dwb kernel-modules"

IMAGE_BOOT_FILES:append = " mcm.dtbo;overlays/mcm.dtbo"
do_image_wic[depends] += "mcm-overlay:do_deploy"
