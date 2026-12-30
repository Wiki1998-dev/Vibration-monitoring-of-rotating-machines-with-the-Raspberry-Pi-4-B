# Loads the overlay of the sensor. SPI is derived from the core clock, which
# otherwise changes between 200 and 500 MHz and with it the clock of the sensor.
RPI_EXTRA_CONFIG:append:raspberrypi4-64 = "\n[all]\ndtoverlay=mcm\ncore_freq_fixed=1"
