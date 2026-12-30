# Machine Condition Monitor for the Raspberry Pi 4 B

Monitors the vibration of motors, pumps and fans and warns before a bearing fails. A Linux kernel driver reads an industrial vibration sensor over SPI at 26.7 kHz, and a service evaluates the data and reports over MQTT.

## License

The kernel driver and its tests are licensed under GPL-2.0-only, everything else under MIT. The device tree files may also be used under MIT or BSD-2-Clause. Each file names its license.

**Author:** Syed Waqar Ul Haq
