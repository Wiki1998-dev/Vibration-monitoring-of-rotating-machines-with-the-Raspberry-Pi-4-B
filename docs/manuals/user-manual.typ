// SPDX-License-Identifier: MIT
#import "theme.typ": *

#show: manual.with(
  title: "Machine Condition Monitor",
  kind: "User Manual",
  subtitle: "Installation, configuration, operation and maintenance",
  number: "MCM-UM-002", revision: "1",
  keywords: ("vibration monitoring", "bearing diagnosis", "installation", "operation"),
  features: (
    [Safety information],
    [Connection and mounting of the sensor],
    [Installation on Raspberry Pi OS and with an own image],
    [First steps without a sensor],
    [All settings with ranges and defaults],
    [Messages, zones and alarms, and what to do],
    [Maintenance, troubleshooting and technical data]),
  summary: (
    ([Document], [MCM-UM-002 Rev 1]),
    ([Product version], [1.0]),
    ([Hardware], [Raspberry Pi 4 B, IIS3DWB]),
    ([Readers], [Installers, operators, maintenance staff]),
    ([See also], [MCM-RM-002 Technical Reference Manual]),
    ([Verification], [73 automated checks])),
)

#front-lists(cols: 1)

= Safety

== Signs in this manual

#tbl((30mm, 1fr), ([Sign], [Meaning]),
  text(weight: "bold", fill: red)[Warning], [Danger to people],
  text(weight: "bold", fill: orange)[Caution], [Danger of damage, of wrong results or of data loss],
  text(weight: "bold", fill: blue)[Note], [Useful information],
  caption: [Signs])

== Intended use

The Machine Condition Monitor observes the vibration of rotating machines such as motors, pumps and fans. It supports the planning of maintenance.

#warning[The monitor has no safety function. It must not be used to protect people or to switch off machines in an emergency. Protective devices of the machine remain necessary, also when the monitor reports no fault.]

#caution[Before you rely on the results, check the installation as described in @check and carry out the commissioning in @commissioning on your machine.]

== Work on the machine

#warning[Rotating parts can catch hands, hair and clothing. Switch the machine off and secure it against restarting before you mount the sensor or lay cables.]

#warning[Housings of machines can be hot, and connection boxes carry dangerous voltage. Let the machine cool down. Do not open electrical parts unless you are qualified to do so.]

- The board and the sensor board are open electronics. Protect them from moisture, dust and metal chips with a housing.
- Fasten cables so that vibration cannot loosen them and they cannot touch moving parts.
- Discharge yourself, for example on a grounded metal part, before you touch the boards.
- The equipment is not approved for areas with a danger of explosion.

= Product description

== What the monitor does

A sensor on the bearing housing measures the vibration in three directions, 26 667 times per second. Every 1.2 seconds the monitor calculates three results:

#tbl((40mm, 1fr, 46mm), ([Result], [Shows], [Typical causes]),
  [Severity, zone A to D], [Overall strength of the vibration], [Unbalance, misalignment, loose foundation],
  [Bearing indicators], [Damage to a part of the bearing, often before the severity rises], [Wear, lack of lubricant, damage by current],
  [Acceleration, kurtosis], [Peaks and impacts], [Impacts, contact between parts],
  caption: [Results])

The results are written to the system log and can be sent to a control system or a database over MQTT. When a result crosses a limit, the monitor sends an event.

#fig(canvas(158, 44,
  nd(0, 14, 34, 17, [*Machine* \ sensor on the \ bearing housing]), nd(50, 14, 38, 17, [*Monitor* \ Raspberry Pi 4 B], fill: navy, stroke: none, color: white), nd(108, 2, 50, 11, [*Control system, dashboard*], fill: white), nd(108, 17, 50, 11, [*Database for trends*], fill: white), nd(108, 32, 50, 11, [*Notification of the staff*], fill: white),
  ar((34, 22.5), (50, 22.5)), lbl(33, 25, 18, [cable]), ar((88, 22.5), (108, 22.5)), ar((98, 22.5), (98, 7.5), (108, 7.5)), ar((98, 22.5), (98, 37.5), (108, 37.5)), lbl(86, 16.5, 14, [MQTT]),
), [The monitor in a plant])

== What you need <parts>

#tbl((52mm, 1fr), ([Item], [Notes]),
  [Raspberry Pi 4 B], [Any memory size],
  [Sensor kit STEVAL-MKI208V1K], [Sensor IIS3DWB on a small board with cable and adapter],
  [Jumper wires], [Seven, as short as possible, for the 40-pin header],
  [microSD card], [16 GB or more],
  [USB-C power supply], [5.1 V, 3 A, for example the official one],
  [Housing with cooling], [The Raspberry Pi works permanently],
  [Network], [Ethernet recommended, with DHCP],
  [PC with card reader], [To write the microSD card],
  caption: [Parts and tools])

= Installation

== Connect the sensor

+ Shut the Raspberry Pi down and unplug its power supply.
+ Connect the seven wires as shown in @fig-header and @tab-wires. The documents of the sensor kit show which pin of the adapter carries which signal.
+ Check the connections a second time before you switch the power on.

#let pin(n) = {
  let used = (("17", "3.3 V", red), ("19", "SDI", blue), ("20", "GND", ink), ("21", "SDO", blue), ("22", "INT1", blue), ("23", "SPC", blue), ("24", "CS", blue))
  used.find(u => u.at(0) == str(n))
}
#fig(canvas(150, 46,
  zone(8, 11, 134, 20, []),
  ..for c in range(20) {
    let x = 12 + c * 6.5
    ((c * 2 + 1, 23), (c * 2 + 2, 14.5)).map(((n, y)) => {
      let u = pin(n)
      nd(x, y, 5, 5, str(n), size: 6.8pt, radius: if n == 1 { 0mm } else { 2.5mm }, fill: if u != none { u.at(2) } else { white },
        color: if u != none { white } else { muted }, stroke: 0.5pt + if u != none { u.at(2) } else { line-gray }, weight: if u != none { "bold" } else { "regular" })
    })
  },
  ..for (n, dx, name, color) in ((17, -5, [3.3 V], red), (19, 0, [SDI], blue), (21, 0, [SDO], blue), (23, 5, [SPC], blue)) {
    let x = 12 + calc.quo(n - 1, 2) * 6.5 + 2.5
    (ar((x, 28), (x, 32), (x + dx, 36), head: false, color: color, width: 0.8pt), lbl(x + dx - 8, 36.8, 16, text(weight: "bold", name), color: color, size: 8pt))
  },
  ..for (n, dx, name, color) in ((20, -4, [GND], ink), (22, 0, [INT1], blue), (24, 4, [CS], blue)) {
    let x = 12 + calc.quo(n - 1, 2) * 6.5 + 2.5
    (ar((x, 14.5), (x + dx, 7), head: false, color: color, width: 0.8pt), lbl(x + dx - 8, 2.8, 16, text(weight: "bold", name), color: color, size: 8pt))
  },
), [Pins of the 40-pin header used by the sensor#detail[ (schematic view)]], label: <fig-header>)

#tbl((24mm, 40mm, 40mm, 1fr), ([Header pin], [Signal of the board], [Signal of the sensor], [Purpose]),
  [17], [3.3 V], [VDD and VDDIO], [Supply],
  [19], [GPIO10, SPI0 MOSI], [SDI], [Data to the sensor],
  [20], [Ground], [GND], [Ground],
  [21], [GPIO9, SPI0 MISO], [SDO], [Data from the sensor],
  [22], [GPIO25], [INT1], [Interrupt],
  [23], [GPIO11, SPI0 SCLK], [SPC], [Clock],
  [24], [GPIO8, SPI0 CE0], [CS], [Chip select],
  caption: [Wires of the sensor], label: <tab-wires>)

#caution[Pins 2 and 4 of the header carry 5 V. The sensor tolerates at most 3.6 V in operation. Never connect it to these pins.]

Pin 1 is at the corner of the header next to the microSD card. The documentation of the Raspberry Pi shows all pins. Extension boards that use the same pins cannot be used at the same time.

== Mount the sensor <mounting>

The position and the fastening of the sensor determine the quality of all results.

#fig(canvas(150, 60,
  place(top + left, dx: 0mm, dy: 0mm, {
    place(top + left, dx: 24mm, dy: 16mm, rect(width: 62mm, height: 30mm, radius: 2mm, fill: rgb("#DDE6EE"), stroke: 0.8pt + navy))
    for i in range(7) { place(top + left, dx: (31 + i * 7) * 1mm, dy: 18mm, line(length: 26mm, angle: 90deg, stroke: 0.6pt + rgb("#A9B9C7"))) }
    place(top + left, dx: 86mm, dy: 21mm, rect(width: 10mm, height: 20mm, radius: (right: 2mm), fill: rgb("#B9CADA"), stroke: 0.8pt + navy))
    place(top + left, dx: 96mm, dy: 28.5mm, rect(width: 26mm, height: 5mm, fill: rgb("#E7ECF1"), stroke: 0.8pt + navy))
    place(top + left, dx: 14mm, dy: 21mm, rect(width: 10mm, height: 20mm, radius: (left: 2mm), fill: rgb("#B9CADA"), stroke: 0.8pt + navy))
    place(top + left, dx: 30mm, dy: 46mm, rect(width: 14mm, height: 4mm, fill: navy))
    place(top + left, dx: 66mm, dy: 46mm, rect(width: 14mm, height: 4mm, fill: navy))
    place(top + left, dx: 4mm, dy: 50mm, line(length: 130mm, stroke: 1pt + muted))
    place(top + left, dx: 88mm, dy: 16.5mm, rect(width: 6mm, height: 4.5mm, radius: 0.5mm, fill: amber, stroke: 0.8pt + navy))
  }),
  ar((91, 16.5), (91, 6), color: orange), ar((94, 18.8), (105, 18.8), color: orange),
  lbl(93, 5, 20, [radial], color: orange, at: left), lbl(106.5, 17.3, 20, [axial], color: orange, at: left),
  lbl(34, 28.5, 42, text(weight: "bold", size: 9pt)[Motor], color: navy), lbl(97, 36, 28, [shaft]),
  ar((122, 9), (95.5, 17.3), width: 0.6pt, color: muted), lbl(120, 3, 30, [*sensor* on the \ bearing housing], color: ink, at: left),
  ar((12, 12), (18, 22), width: 0.6pt, color: muted), lbl(0, 4, 30, [second bearing], at: left),
), [Position of the sensor on the bearing housing])

#tbl((1fr, 1fr), ([Do], [Do not]),
  [Mount the sensor on the housing of the bearing, close to the load.], [Mount it on sheet metal, covers or cooling fins.],
  [Clean and flatten the surface. Use screws or a thin layer of hard glue.], [Use soft tape, foam or a magnet: high frequencies are lost, and the bearing diagnosis fails.],
  [Point one axis in the radial direction and one along the shaft.], [Mount the sensor on a loose or painted, flexible part.],
  [Fasten the cable close to the sensor.], [Let the cable swing: it pulls on the sensor and simulates vibration.],
  caption: [Mounting the sensor])

The kit comes with adhesive pads. They are sufficient for a first trial. For permanent operation use the holes in the corners of the sensor board.

== Install on Raspberry Pi OS <install>

This is the recommended way. The monitor needs Raspberry Pi OS (64-bit) with Debian 13 and Linux 6.18 or later.

+ Write _Raspberry Pi OS Lite (64-bit)_ to the microSD card with Raspberry Pi Imager. In its settings, choose the host name, your user name and a password, and switch SSH on.
+ Insert the card, connect network and power supply, and log in with `ssh USER@HOSTNAME`.
+ Update the system and restart it, so that kernel and headers have the same version:
  ```sh
  sudo apt update && sudo apt full-upgrade
  sudo apt install git build-essential linux-headers-rpi-v8
  sudo reboot
  ```
+ Load the sources and build the packages. This takes some minutes:
  ```sh
  repo=Vibration-monitoring-of-rotating-machines-with-the-Raspberry-Pi-4-B
  git clone https://github.com/Wiki1998-dev/$repo mcm && cd mcm
  sudo apt build-dep ./
  dpkg-buildpackage -us -uc -b
  ```
+ #block(breakable: false)[Install them. The driver is built for your kernel in this step:
  ```sh
  sudo apt install ../iis3dwb-dkms_1.0_all.deb ../mcmd_1.0_arm64.deb
  ```]
+ #block(breakable: false)[Switch the sensor on in the boot configuration:
  ```sh
  printf '[all]\ndtoverlay=mcm\ncore_freq_fixed=1\n' | \
      sudo tee -a /boot/firmware/config.txt
  ```]
+ Shut down with `sudo poweroff`, connect the sensor if you have not done so yet, and switch the power on again.

#caution[Do not leave out `core_freq_fixed=1`. Without it the clock of the sensor can rise to 25 MHz, although only 10 MHz are allowed. Wrong values would be the result.]

If INT1 is connected to another GPIO, for example GPIO24, write `dtoverlay=mcm,int_pin=24`.

== Build an own image with Yocto <image>

This way is meant for series devices. It creates a small image that contains nothing but the monitor. It needs a PC with Linux, about 100 GB of free disk space and several hours.

+ Install the packages that the Yocto Project requires for your distribution.
+ #block(breakable: false)[Load the sources:
  ```sh
  mkdir yocto && cd yocto
  git clone -b 2.18 https://github.com/openembedded/bitbake
  git clone -b wrynose https://github.com/openembedded/openembedded-core
  git clone -b wrynose https://github.com/openembedded/meta-openembedded
  git clone -b wrynose https://github.com/agherzan/meta-raspberrypi
  repo=Vibration-monitoring-of-rotating-machines-with-the-Raspberry-Pi-4-B
  git clone https://github.com/Wiki1998-dev/$repo mcm
  ```]
+ #block(breakable: false)[Prepare the build folder:
  ```sh
  export BITBAKEDIR=$PWD/bitbake
  . openembedded-core/oe-init-build-env build
  bitbake-layers add-layer ../meta-openembedded/meta-oe \
      ../meta-openembedded/meta-python ../meta-openembedded/meta-networking \
      ../meta-raspberrypi ../mcm/yocto/meta-mcm
  ```]
+ #block(breakable: false)[Add these lines to `conf/local.conf`:
  ```sh
  MACHINE = "raspberrypi4-64"
  INIT_MANAGER = "systemd"
  EXTRA_IMAGE_FEATURES += "allow-empty-password empty-root-password allow-root-login"
  ```]
+ #block(breakable: false)[Build the image and write it to the card. Replace `sdX` by the name of the card, which `lsblk` shows:
  ```sh
  bitbake mcm-image
  cd tmp/deploy/images/raspberrypi4-64
  bzcat mcm-image-raspberrypi4-64.rootfs.wic.bz2 | \
      sudo dd of=/dev/sdX bs=8M conv=fdatasync status=progress
  ```]
+ Start the Raspberry Pi, log in as `root`, and set a password at once with `passwd`.

#caution[`dd` overwrites the device without asking. A wrong name destroys the data on another disk. Check the name and the size of the card in the output of `lsblk`.]

#warning[With the third line in `local.conf`, everybody can log in without a password. This is meant for the first start only. Set a password before you connect the device to the network of the plant.]

In this image you are logged in as `root`. Leave out `sudo` in the commands of the following chapters.

== Check the installation <check>

#tbl((10mm, 1fr, 62mm), ([Step], [Command], [Expected result]),
  [1], [`cat /sys/bus/iio/devices/iio:device0/name`], [`iis3dwb`],
  [2], [`vcgencmd measure_clock core`], [about 500 000 000, also when the system is idle],
  [3], [`cat /sys/bus/iio/devices/iio:device0/in_temp_raw`], [a number, 0 means 25 °C],
  [4], [`systemctl status mcmd`], [`active (running)`],
  [5], [`journalctl -u mcmd -f`], [A line `condition` every 1.2 s],
  [6], [`sudo cat /sys/kernel/debug/iio/iio:device0/statistics`], [`samples` rises; `overruns` and `errors` do not rise],
  caption: [Check after the installation])

If a result differs, see @trouble.

== First steps without a sensor <model>

A model in the kernel can take the place of the sensor and its wires until the sensor arrives. Driver, service and messages are the same as later on the machine. Install the packages as described in @install, but leave out the boot configuration. Then change to the folder `linux/tests/model` of the sources, and watch the results in a second window with `journalctl -u mcmd -f`.

#tbl((58mm, 1fr), ([Command], [What happens]),
  [`sudo ./model.sh start`], [A line `condition` every 1.2 s with zone A and about 1.0 mm/s.],
  [`sudo ./model.sh vibration 6`], [Severity 6 mm/s. After about 6 s an event reports zone D.],
  [`sudo ./model.sh vibration 1` \ `sudo ./model.sh bearing on`], [The severity falls back to zone A, but an event reports an alarm for `outer_race`: the damage is visible before the severity rises.],
  [`sudo ./model.sh bearing off`], [After about 6 s the bearing is `good` again.],
  [`sudo ./model.sh fault supply`], [The sensor loses its supply for a moment: `no_data`, then `running`.],
  [`sudo ./model.sh fault wire`], [The data line is broken for 3 s: `no_data`, then `running`.],
  [`sudo ./model.sh report 60`], [Losses and processor load within 60 s. `overruns` must be 0.],
  [`sudo ./model.sh stop`], [The model is removed. Do this before you connect the sensor.],
  caption: [Commands of the model])

To see whether the Raspberry Pi has enough reserves for your other programs, start them, or `stress-ng --cpu 4 --io 2` from the package `stress-ng`, and run `report 600` at the same time.

#caution[The model checks neither the SPI bus nor the wires, and its results say nothing about a machine. When the sensor is connected, carry out all steps in @check.]

== Commissioning on the machine <commissioning>

+ Enter the data of the machine and of the bearing, see @config.
+ With the machine at a standstill, the velocity of all axes should be close to 0.
+ Start the machine and let it reach its operating speed and temperature.
+ Compare the severity with a calibrated vibration meter at the same place. The values should agree within the tolerance of both instruments.
+ Look at the statistics after one day. `overruns` and `errors` must not have risen.
+ Let the monitor run for some days. Write down the usual severity and the usual indicators of the bearing. They are the reference for later changes.
+ Make a recording of the sound machine, see @recording.

= Configuration <config>

== Change the settings

The settings are in the file `/etc/mcmd.conf`. Change them with a text editor and restart the service:

```sh
sudo nano /etc/mcmd.conf
sudo systemctl restart mcmd
systemctl status mcmd
```

Lines that begin with `#` are comments. If the file contains an error, the service does not start and reports the file, the line and the reason:

```
/etc/mcmd.conf:8: a number is missing or invalid
```

== Machine

#tbl((32mm, 26mm, 24mm, 1fr), ([Setting], [Range], [Default], [Meaning]),
  [`name`], [1 to 63 characters], [`machine`], [Name of the machine, part of the MQTT topic. Not allowed: `/ + # " \`],
  [`shaft_rpm`], [0 to 100 000], [0], [Speed of the shaft at the bearing in r/min. 0 switches the bearing diagnosis off.],
  [`velocity_limits`], [0.01 to 1000, rising], [1.4, 2.8, 4.5], [Limits between the zones A/B, B/C and C/D in mm/s],
  [`confirm`], [1 to 1000], [5], [Number of consecutive measurements that confirm a change; one takes 1.2 s],
  caption: [Section `[machine]`])

#caution[The default limits are an example. Take the limits for your machine from the edition of ISO 20816-3 that applies to it, or from the manufacturer. They depend on the size of the machine and on its foundation.]

== Bearing

#tbl((32mm, 26mm, 24mm, 1fr), ([Setting], [Range], [Default], [Meaning]),
  [`balls`], [0 to 200], [0], [Number of balls or rollers. 0: unknown, no diagnosis],
  [`ball_diameter`], [0.01 to 1000], [1], [Diameter of the rolling elements],
  [`pitch_diameter`], [0.01 to 10 000], [5], [Diameter of the circle through the centers of the rolling elements, in the same unit],
  [`contact_angle`], [0 to 60], [0], [Contact angle in degrees; 0 for deep groove ball bearings],
  [`envelope_band`], [100 to 13 000, rising], [2000, 6000], [Frequency range in Hz for the diagnosis. The sensor measures up to 6000 Hz.],
  [`limits`], [1 to 1000, rising], [5, 10], [Warning and alarm of the bearing indicators],
  caption: [Section `[bearing]`])

The dimensions are in the data sheet of the bearing. If only the outer diameter and the bore are known, half of their sum is a good approximation of the pitch diameter.

== MQTT

#tbl((32mm, 26mm, 24mm, 1fr), ([Setting], [Range], [Default], [Meaning]),
  [`host`], [name or address], [empty], [Broker. Empty: results go to the system log only],
  [`port`], [1 to 65 535], [1883], [Usually 1883 without and 8883 with encryption],
  [`topic`], [text], [`machines`], [First part of the topic],
  [`username`], [text], [empty], [Needs `ca_file`, so that the password is encrypted],
  [`password_file`], [path], [empty], [File with the password in the first line],
  [`ca_file`], [path], [empty], [Certificates of trusted authorities; switches the encryption on],
  caption: [Section `[mqtt]`])

== Example

A pump is driven at 1480 r/min. Its bearing is a 6205 with nine balls of 7.94 mm on a pitch diameter of 39.04 mm. The broker requires a password.

```ini
[machine]
name = pump-1
shaft_rpm = 1480
velocity_limits = 1.4, 2.8, 4.5
confirm = 5

[bearing]
balls = 9
ball_diameter = 7.94
pitch_diameter = 39.04
contact_angle = 0
envelope_band = 2000, 6000
limits = 5, 10

[mqtt]
host = broker.example.com
port = 8883
topic = machines
username = pump-1
password_file = /etc/mcmd.password
ca_file = /etc/ssl/certs/ca-certificates.crt
```

Protect the file with the password: `sudo chmod 600 /etc/mcmd.password`.

The monitor calculates the rates of the bearing from these data. You do not need them for the operation, but they help to compare the results with other instruments:

#tbl((1fr, 34mm, 34mm, 34mm), ([Damaged part], [Factor], [at 1480 r/min], [at 2960 r/min]),
  [Outer race], [3.585], [88.4 Hz], [176.8 Hz],
  [Inner race], [5.415], [133.6 Hz], [267.2 Hz],
  [Rolling element], [4.714], [116.3 Hz], [232.6 Hz],
  [Cage], [0.398], [9.8 Hz], [19.7 Hz],
  caption: [Rates for the bearing 6205])

= Operation

The monitor starts with the Raspberry Pi and works without an operator.

== See the results

On the Raspberry Pi:

```sh
journalctl -u mcmd -f          # current messages
journalctl -u mcmd --since today | grep event
```

On another computer, over MQTT:

```sh
mosquitto_sub -h broker.example.com -p 8883 --capath /etc/ssl/certs \
              -u USER -P PASSWORD -t 'machines/pump-1/#' -v
```

== Messages

#tbl((52mm, 1fr, 28mm), ([Topic], [Content], [When]),
  [`machines/pump-1/condition`], [All measured values], [every 1.2 s],
  [`machines/pump-1/event`], [Change of a zone or of a bearing indicator], [at a change],
  [`machines/pump-1/status`], [`running`, `no_data` with the reason, `stopped`], [at a change],
  [`machines/pump-1/online`], [`true` or `false`], [at a change],
  caption: [Topics])

The last `event`, `status` and `online` message is stored by the broker. A program that connects later receives it at once. If the monitor loses its power or its network, the broker changes `online` to `false`.

=== Measured values

```json
{"time":"2026-12-28T22:03:03Z","zone":"A",
 "velocity_rms_mm_s":[0.903,0.084,0.096],
 "acceleration_rms_m_s2":[0.764,0.192,0.190],
 "acceleration_peak_m_s2":[5.959,0.818,0.793],
 "kurtosis":[21.217,3.017,2.990],
 "bearing":{"outer_race":205.45,"inner_race":2.49,"ball":2.36,"cage":1.80},
 "rate_hz":26667.0,"gaps":0}
```

This example is the evaluation of a test signal for a machine with a damaged outer race. The severity is still in zone A, but the indicator of the outer race and the kurtosis are clearly too high.

#tbl((50mm, 1fr), ([Field], [Meaning]),
  [`time`], [Time of the evaluation, UTC],
  [`zone`], [Confirmed zone, A to D],
  [`velocity_rms_mm_s`], [Severity of the axes x, y, z in mm/s, 10 to 1000 Hz. The highest value determines the zone.],
  [`acceleration_rms_m_s2`], [RMS of the acceleration in m/s² without gravity],
  [`acceleration_peak_m_s2`], [Highest acceleration in the window],
  [`kurtosis`], [About 3 for normal vibration. Higher values mean impacts.],
  [`bearing`], [Indicators of the four parts of the bearing. Missing if no bearing or no speed is configured.],
  [`temperature_c`], [Temperature of the sensor in °C. Missing when a recording is evaluated.],
  [`rate_hz`], [Measured sampling rate, usually within some percent of 26 667],
  [`gaps`], [Number of interruptions since the start of the service],
  caption: [Fields of `condition`])

=== Events

```json
{"time":"2026-12-28T22:03:03Z","kind":"bearing","subject":"outer_race",
 "from":"good","to":"alarm","value":180.371}
```

#tbl((26mm, 1fr), ([Field], [Meaning]),
  [`kind`], [`severity` for a change of the zone, `bearing` for an indicator],
  [`subject`], [`machine`, or the part: `outer_race`, `inner_race`, `ball`, `cage`],
  [`from`, `to`], [Zones `A` to `D`, or `good`, `warning`, `alarm`],
  [`value`], [Measured value at the change],
  caption: [Fields of `event`])

= Alarms <alarms>

== Zones

#tbl((14mm, 50mm, 1fr), ([Zone], [Meaning], [Recommended action]),
  text(weight: "bold", fill: rgb("#1E7B45"))[A], [Like a new machine], [None],
  text(weight: "bold", fill: rgb("#1E7B45"))[B], [Acceptable for long-term operation], [None. Observe the trend.],
  text(weight: "bold", fill: orange)[C], [Only for a limited time], [Look for the cause. Plan the repair for the next opportunity. Observe the machine more often.],
  text(weight: "bold", fill: red)[D], [The vibration can cause damage], [Inform the person responsible for the machine at once and decide about stopping it.],
  caption: [Zones and actions])

A fast rise within a zone is also a reason to act, even if no limit is reached.

== Bearing indicators

#tbl((24mm, 32mm, 1fr), ([State], [Indicator (default)], [Recommended action]),
  text(weight: "bold", fill: rgb("#1E7B45"))[good], [below 5], [None. A sound bearing has values of about 1 to 3.],
  text(weight: "bold", fill: orange)[warning], [5 to 10], [Check the lubrication and the trend. Order a spare bearing.],
  text(weight: "bold", fill: red)[alarm], [above 10], [Confirm the finding with a second measurement or a recording. Plan the replacement of the bearing.],
  caption: [Bearing indicators and actions])

#tbl((34mm, 1fr), ([Part], [Common causes of damage]),
  [Outer race], [Overload, wrong fit, vibration at standstill, dirt],
  [Inner race], [Wrong fit on the shaft, unbalance, overload],
  [Rolling element], [Lack of lubricant, dirt, electric current through the bearing],
  [Cage], [Lack of lubricant, high acceleration, misalignment],
  caption: [Parts of the bearing])

== Is the alarm real?

- Is the configured speed correct? The indicators are only valid at the speed `shaft_rpm`. With a frequency converter the speed may have changed.
- Is the bearing in the configuration the bearing in the machine?
- Was there work on the machine or nearby at that time?
- Is the sensor still tight, and is its cable fastened?
- Does a neighboring machine run at the same speed?

A change is reported only after five consecutive measurements, about 6 s. To return to a lower level, the value must fall 10 % below the limit.

= Maintenance

== Service

#tbl((66mm, 1fr), ([Command], [Effect]),
  [`sudo systemctl restart mcmd`], [Restarts the service, for example after a change of the settings],
  [`sudo systemctl stop mcmd`], [Stops the monitoring until the next start of the Raspberry Pi],
  [`sudo systemctl disable --now mcmd`], [Stops it permanently],
  [`sudo systemctl enable --now mcmd`], [Switches it on again],
  [`sudo modprobe -r iis3dwb`, \ `sudo modprobe iis3dwb`], [Loads the driver again, for example after the sensor has been connected],
  [`journalctl -u mcmd -b`], [Shows all messages since the last start of the Raspberry Pi],
  caption: [Commands for the service])

== Record data <recording>

A recording stores the raw samples. It can be evaluated again later, for example to try other settings, and it is the best evidence for a specialist. One minute needs about 26 MB.

```sh
sudo -s
systemctl stop mcmd
cd /sys/bus/iio/devices/iio:device0
echo 0.004785645 > in_accel_scale
for channel in in_accel_x in_accel_y in_accel_z in_timestamp; do
    echo 1 > scan_elements/${channel}_en
done
echo 32768 > buffer/length
echo 1 > buffer/enable
cat /dev/iio:device0 > /var/tmp/recording.bin    # end with Ctrl+C
echo 0 > buffer/enable
systemctl start mcmd
```

Copy the file to the PC if you want to keep it, because the system deletes old files in `/var/tmp`. To evaluate a recording:

```sh
mcmd -c /etc/mcmd.conf -r /var/tmp/recording.bin
```

#note[Leave out the host in the `[mqtt]` section of the configuration that you use for this, or the results of the recording are sent as current values.]

== Regular checks

#tbl((34mm, 1fr), ([Interval], [Check]),
  [Monthly], [Topic `status` shows `running`; `gaps` does not rise continuously],
  [Monthly], [Security updates: `sudo apt update && sudo apt full-upgrade`, then restart. The driver is built again automatically.],
  [Every 6 months], [Sensor and cable are tight, housing is dry and clean],
  [After a repair], [Bearing type and speed in the configuration, new reference values],
  [Yearly], [Comparison with a calibrated vibration meter],
  caption: [Regular checks])

== New version of the monitor

```sh
cd mcm && git pull
sudo apt build-dep ./ && dpkg-buildpackage -us -uc -b
sudo apt install ../iis3dwb-dkms_*_all.deb ../mcmd_*_arm64.deb
```

Your configuration is kept. Before you write a new card, save `/etc/mcmd.conf` and the file with the password.

= Troubleshooting <trouble>

== The monitor reports no data

The topic `status` and the system log show the reason after `no_data`.

#tbl((56mm, 1fr, 1.25fr), ([Reason], [Cause], [Remedy]),
  [`no IIO device 'iis3dwb'`], [Overlay not loaded, or the sensor did not answer when the system started], [Look at `sudo dmesg | grep iis3dwb`. Without a line: check `config.txt`. With an error: check the wires, then load the driver again.],
  [`buffer/enable: No such device or address`], [The sensor does not answer any more], [Check the seven wires, mainly SDI, SDO, SPC and CS.],
  [`no data from the sensor`], [INT1 is not connected, or the contact was lost for a moment], [Check INT1 and the supply. The service tries again by itself.],
  [`read: No such device`], [The driver was removed, for example during an update], [The service continues when the driver is loaded again.],
  caption: [Reasons for `no_data`])

== Other faults

#tbl((52mm, 1fr, 1.35fr), ([Observation], [Cause], [Remedy]),
  [Kernel log: `no IIS3DWB: identity 0x00` or `0xff`], [Wrong or loose wire, no supply], [Compare with @tab-wires. SDI and SDO are often exchanged.],
  [Kernel log: `cannot read samples`, `errors` rises], [Interference on the wires], [Use shorter wires, away from motor cables. Lower the speed with `dtoverlay=mcm,speed=8000000`.],
  [No driver after a kernel update], [Headers of the new kernel are missing], [`sudo apt install linux-headers-rpi-v8`; `dkms status` must show `installed`.],
  [Service does not start], [Error in the configuration], [`journalctl -u mcmd` shows the file and the line.],
  [`mqtt: connection lost, trying again`], [Network or broker not available], [Check the network, `host` and `port`. The connection is restored automatically.],
  [`mqtt:` with a message of the broker], [Broker refuses the connection], [Check the user name, the password file and `ca_file`.],
  [No indicators in `bearing`], [`shaft_rpm` or `balls` is 0], [Complete the configuration.],
  [`gaps` rises continuously], [The Raspberry Pi is overloaded or too hot], [Stop other programs, improve the cooling. Look at `overruns` in the statistics.],
  [Severity is close to 0 although the machine is running], [Sensor is loose, or the machine rotates below 700 r/min], [Check the mounting. Vibration below 10 Hz is not measured.],
  [Indicators are always close to 1 although the bearing is damaged], [Wrong settings, soft mounting or unsuitable band], [Check the settings and @mounting. Try another `envelope_band` with a recording.],
  [Wrong time in the messages], [No access to a time server], [Allow NTP in the network.],
  caption: [Other faults])

#block(breakable: false)[
== Report an error

Open an issue in the project on GitHub and attach the file that these commands create. First remove names and addresses that should not become public.

```sh
journalctl -u mcmd -b > mcm-log.txt
sudo dmesg >> mcm-log.txt
dkms status >> mcm-log.txt
sudo cat /sys/kernel/debug/iio/iio:device0/statistics >> mcm-log.txt
```
]

= Technical data

#tbl((66mm, 1fr), ([Property], [Value]),
  [Sensor], [IIS3DWB, 3 axes, range ±16 g],
  [Sampling rate], [26 667 Hz per axis, nominal],
  [Frequency range of the sensor], [0 to 6 kHz (±3 dB)],
  [Severity], [RMS velocity, 10 to 1000 Hz, three axes],
  [Accuracy of the calculation], [within 1 % from 12 to 990 Hz, without the error of the sensor],
  [Lowest speed for a complete severity], [about 700 r/min],
  [Interval of the results], [1.23 s],
  [Delay of an alarm], [about 6 s with the default `confirm = 5`],
  [Bearing diagnosis], [Outer race, inner race, rolling element, cage; constant speed],
  [Operation without network], [Unlimited; events are kept until the broker returns (up to 1000 messages)],
  [Interfaces], [Ethernet or Wi-Fi, MQTT 3.1.1 with optional TLS, SSH],
  [Supply], [5.1 V, 3 A through USB-C],
  [Temperature of the sensor], [−40 to +105 °C (data sheet); frequent operation above 50 °C shortens its lifetime],
  [Operating system], [Raspberry Pi OS (64-bit) with Debian 13, or own image with Yocto 6.0; Linux 6.18],
  caption: [Technical data])

The permitted temperature and humidity of the board are given in the documents of its manufacturer.

= Glossary, revisions and legal information

== Glossary

#tbl((36mm, 1fr), ([Term], [Explanation]),
  [Broker], [Server that distributes MQTT messages],
  [Envelope], [Curve that follows the strength of a vibration; shows repeated impacts],
  [Harmonic], [Multiple of a frequency],
  [Kurtosis], [Measure of how strongly single peaks stand out],
  [Pitch diameter], [Diameter of the circle through the centers of the rolling elements],
  [RMS], [Root mean square, the effective value of a vibration],
  [Severity], [RMS velocity between 10 and 1000 Hz],
  [Unbalance], [Uneven mass of a rotating part; causes vibration at the speed of the shaft],
  caption: [Glossary])

== Revision history

#tbl((18mm, 32mm, 1fr), ([Revision], [Date], [Changes]),
  [1], [29 December 2026], [First version, for product version 1.0],
  caption: [Revision history])

== Legal information

#legal
