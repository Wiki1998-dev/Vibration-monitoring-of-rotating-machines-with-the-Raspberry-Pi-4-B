# Machine Condition Monitor for the Raspberry Pi 4 B

Monitors the vibration of motors, pumps and fans and warns before a bearing fails. A Linux kernel driver reads an industrial vibration sensor over SPI at 26.7 kHz, and a service evaluates the data and reports over MQTT.

```mermaid
flowchart LR
    S[IIS3DWB<br>vibration sensor<br>3 axes, 26.7 kHz]
    subgraph PI [Raspberry Pi 4 B, Linux 6.18]
        D[Kernel driver<br>iis3dwb] -- IIO buffer --> M[Service<br>mcmd]
    end
    S -- "SPI, 10 MHz" --> D
    S -- "interrupt, 208 Hz" --> D
    M -- MQTT --> B[Broker]
```

| Part | Folder | Content |
|---|---|---|
| Kernel driver | [`linux/driver/`](linux/driver) | IIO driver with hardware FIFO, interrupt, exact time stamps and recovery from errors |
| Device tree | [`linux/overlay/`](linux/overlay), [`linux/bindings/`](linux/bindings) | Overlay for the Raspberry Pi 4 B and formal binding |
| Service | [`service/`](service) | Vibration severity, bearing diagnosis, alarms, MQTT, systemd |
| Packages | [`debian/`](debian) | Installation on Raspberry Pi OS, driver with DKMS |
| Image | [`yocto/meta-mcm/`](yocto/meta-mcm) | Yocto layer on top of `meta-raspberrypi` (Yocto 6.0 "wrynose") |

**Manuals:** [Technical Reference Manual](docs/MCM-RM-002_Technical_Reference_Manual.pdf) (architecture, driver, algorithms, all design decisions, verification) and [User Manual](docs/MCM-UM-002_User_Manual.pdf) (wiring, installation, settings, alarms, troubleshooting).

## What it measures

**Severity** is the RMS velocity from 10 to 1000 Hz, the quantity used by ISO 20816. It rises with unbalance, misalignment and looseness. The result is a zone from A (as new) to D (damage possible). The limits are set in the configuration because they depend on the machine.

**Bearing condition.** A damaged race hits every rolling element, at a rate that follows from the geometry of the bearing and the speed of the shaft. The impacts excite high frequencies long before the severity rises. The service filters a high band, takes its envelope and looks for these rates:

| Damaged part | Rate for a 6205 bearing |
|---|---|
| Outer race | 3.585 × shaft speed |
| Inner race | 5.415 × shaft speed |
| Rolling element | 4.714 × shaft speed |
| Cage | 0.398 × shaft speed |

Example with the test signal of a pump with a damaged outer race: the severity is still in zone A, but the bearing raises an alarm. The first message goes to `machines/pump-1/event`, the second to `machines/pump-1/condition`:

```json
{"time":"2026-12-28T22:03:03Z","kind":"bearing","subject":"outer_race","from":"good","to":"alarm","value":180.371}
{"time":"2026-12-28T22:03:03Z","zone":"A","velocity_rms_mm_s":[0.903,0.084,0.096],
 "acceleration_rms_m_s2":[0.764,0.192,0.190],"acceleration_peak_m_s2":[5.959,0.818,0.793],
 "kurtosis":[21.217,3.017,2.990],"bearing":{"outer_race":205.45,"inner_race":2.49,"ball":2.36,"cage":1.80},
 "rate_hz":26667.0,"gaps":0}
```

## Hardware

| | |
|---|---|
| Board | Raspberry Pi 4 B |
| Sensor | ST IIS3DWB on an adapter board, for example STEVAL-MKI208V1K |

| Signal | Header pin | GPIO | Sensor |
|---|---|---|---|
| 3.3 V | 17 | | VDD, VDDIO |
| Data to the sensor | 19 | GPIO10 | SDI |
| Ground | 20 | | GND |
| Data from the sensor | 21 | GPIO9 | SDO |
| Interrupt | 22 | GPIO25 | INT1 |
| Clock | 23 | GPIO11 | SPC |
| Chip select | 24 | GPIO8 | CS |

Pins 2 and 4 carry 5 V, which can destroy the sensor. Mount the sensor rigidly: with a screw or thin glue on the bearing housing. Tape or a magnet dampens the high frequencies that the bearing diagnosis needs.

## Install on Raspberry Pi OS

Raspberry Pi OS (64-bit) with Debian 13 and Linux 6.18 or later:

```sh
sudo apt update && sudo apt full-upgrade
sudo apt install git build-essential linux-headers-rpi-v8
sudo reboot

git clone https://github.com/Wiki1998-dev/Vibration-monitoring-of-rotating-machines-with-the-Raspberry-Pi-4-B mcm && cd mcm
sudo apt build-dep ./
dpkg-buildpackage -us -uc -b
sudo apt install ../iis3dwb-dkms_1.0_all.deb ../mcmd_1.0_arm64.deb
printf '[all]\ndtoverlay=mcm\ncore_freq_fixed=1\n' | sudo tee -a /boot/firmware/config.txt
sudo reboot
```

Then `journalctl -u mcmd -f` shows a result every 1.2 seconds. The settings are in `/etc/mcmd.conf`.

`core_freq_fixed=1` is necessary: SPI is derived from the core clock, which otherwise changes between 200 and 500 MHz. The sensor could then be driven with 25 MHz instead of 10 MHz.

The [User Manual](docs/MCM-UM-002_User_Manual.pdf) also describes how to build an own image with Yocto.

## Try it without a sensor

A model in the kernel can take the place of the sensor and its wires on the Raspberry Pi. Driver, service and MQTT stay the same. Install the packages without the lines in `config.txt`, then:

```sh
sudo linux/tests/model/model.sh start         # machine in good condition, zone A
sudo linux/tests/model/model.sh vibration 6   # zone D after 6 s
sudo linux/tests/model/model.sh vibration 1
sudo linux/tests/model/model.sh bearing on    # zone A, but an alarm for the outer race
sudo linux/tests/model/model.sh fault supply  # no_data, then running again
sudo linux/tests/model/model.sh report 60     # samples, losses and processor load
sudo linux/tests/model/model.sh stop
```

The model does not check the SPI bus and the wires. This is part of the [commissioning](#commissioning) with the sensor.

## Design decisions

The most important ones; the reference manual contains all 26 with their alternatives.

- **No microcontroller:** the memory of the sensor holds 19 ms. The driver reads it after 4.8 ms, so Linux has 14.4 ms to react. This is possible in the kernel, but not reliably in a program with `spidev`.
- **Exact sample times:** the interrupt marks a known sample, and it can be late but never early. The driver follows the *earliest* interrupts ([`sample_clock.h`](linux/driver/sample_clock.h)) and starts with the calibrated rate that the sensor reports. The error stays below 20 µs in normal operation.
- **Loss is always visible:** the fill level is read before and after every transfer. After an overrun the rest is discarded as well, so the gap is long enough to be recognized. A spectrum is never calculated over a gap.
- **Loose wires are expected:** the complete setup is repeated at every start, a missing interrupt line is silent, and a broken data line cannot occupy the processor.
- **Survives kernel updates:** DKMS builds the driver again for every new kernel.

## Tests

| What | How | Result |
|---|---|---|
| Kernel driver and service | In the Raspberry Pi kernel 6.18 in QEMU, with a model of the sensor that follows the data sheet, counts forbidden accesses and fails on purpose. KASAN, lockdep and the sleep checker are on. | 19 tests |
| Sample times | Nine scenarios with inaccurate sensors and busy systems | 9 tests |
| Complete system | Installed packages with the original kernel of Raspberry Pi OS, systemd and an MQTT broker in QEMU, with the model of the sensor | 20 checks |
| Overlay | Applied to the device tree of the Raspberry Pi 4 B with its own tool | 10 checks |
| Service | Signals with known content, recordings, a real MQTT broker that starts late and restarts | 7 + 8 tests |
| Style | `checkpatch.pl --strict`, `sparse` and `dt_binding_check` | clean |

```sh
# Sample times and service
make -C linux/tests/clock test
cmake -S service -B build/service -G Ninja -DSANITIZE=ON && cmake --build build/service && ctest --test-dir build/service

# Driver and service in QEMU; the kernel is built once
linux/tests/build-kernel.sh /path/to/raspberrypi/linux build/kernel
KERNEL_BUILD=$PWD/build/kernel linux/tests/run.sh
```

Packages on Ubuntu 24.04: `cmake ninja-build gcc-aarch64-linux-gnu qemu-system-arm device-tree-compiler libmosquitto-dev mosquitto mosquitto-clients pkg-config flex bison bc libssl-dev cpio`. How the overlay and the complete system are tested is shown in [`ci.yml`](.github/workflows/ci.yml).

Build the manuals, after `pip install typst matplotlib` and `apt install fonts-ibm-plex`:

```sh
docs/manuals/build.sh
```

## Commissioning

For every new device and machine:

1. Install the packages, restart, and check `cat /sys/bus/iio/devices/iio:device0/name`: `iis3dwb`
1. Check `vcgencmd measure_clock core` (500 MHz), and SPI0 with an oscilloscope: mode 3, clock 10 MHz
1. `cat /sys/bus/iio/devices/iio:device0/in_accel_z_raw` shows about 1 g with the sensor lying flat (stop the service first)
1. Stream for 24 hours: `overruns` and `errors` in `/sys/kernel/debug/iio/iio:device0/statistics` stay at 0
1. Repeat this for an hour under load, for example with `stress-ng`
1. Compare the velocity with a calibrated instrument or a vibration calibrator (159.2 Hz)
1. Interrupt the supply of the sensor for a moment: the service reports `no_data` and then `running` again
1. Record a machine with a sound and with a damaged bearing, and adjust `envelope_band` and `limits`

## Limits

- The sensor is specified up to 6 kHz. The bearing diagnosis therefore uses the band from 2 to 6 kHz.
- The shaft speed is a fixed setting. Machines with variable speed need a speed signal.
- The diagnosis supports a decision about maintenance. It is no safety function and does not replace the protection of the machine.
- The limits in the example configuration are placeholders to be replaced by the values for your machine from the current edition of ISO 20816-3 or its manufacturer.

## License

The kernel driver and its tests are licensed under GPL-2.0-only, everything else under MIT. The device tree files may also be used under MIT or BSD-2-Clause. Each file names its license.

**Author:** Syed Waqar Ul Haq
