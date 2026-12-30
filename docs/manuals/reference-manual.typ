// SPDX-License-Identifier: MIT
#import "theme.typ": *

#show: manual.with(
  title: "Machine Condition Monitor",
  kind: "Technical Reference Manual",
  subtitle: "Vibration monitoring of rotating machines with the Raspberry Pi 4 B",
  number: "MCM-RM-002", revision: "1",
  keywords: ("Raspberry Pi 4", "embedded Linux", "SPI", "IIO", "condition monitoring"),
  features: (
    [Architecture and data path from the sensor to the message],
    [SPI, interrupt and clock of the Raspberry Pi 4 B],
    [Linux kernel driver for the IIS3DWB and monitoring service],
    [Methods of the vibration analysis, with formulas and accuracy],
    [All 26 design decisions with their alternatives],
    [Verification: requirements, tests, results and commissioning checks]),
  summary: (
    ([Document], [MCM-RM-002 Rev 1]),
    ([Product version], [1.0]),
    ([Hardware], [Raspberry Pi 4 B, IIS3DWB]),
    ([Software], [Raspberry Pi OS 13, Linux 6.18]),
    ([Readers], [Developers, testers]),
    ([See also], [MCM-UM-002 User Manual]),
    ([Verification], [73 automated checks])),
)

#front-lists()

= About this document

== Purpose and readers

This manual describes how the Machine Condition Monitor for the Raspberry Pi 4 B is built and why it is built that way. It is written for engineers who develop, test, port or review the system. Installation and operation are described in the user manual, MCM-UM-002.

The source code is the final reference. File names in this manual are relative to the top folder of the project.

#caution[The accuracies in this manual are results of the automated tests in @verification. The accuracy of an installed system also depends on the sensor and its mounting. Carry out the commissioning checks in @commissioning-checks before productive use.]

== Conventions

#tbl((34mm, 1fr), ([Notation], [Meaning]),
  [`0x1F`], [Hexadecimal number],
  [`iis3dwb_probe()`], [Function, file, command or setting],
  [Digit], [Smallest step of a raw value of the sensor (LSB)],
  [g], [Standard acceleration, 9.80665 m/s²],
  [KB, kB], [1024 bytes, 1000 bytes],
  [Watermark], [Fill level of the sensor memory at which the sensor raises its interrupt],
  caption: [Notation])

== Abbreviations

#tbl((22mm, 1fr, 22mm, 1fr), ([Term], [Meaning], [Term], [Meaning]),
  [CS], [Chip select], [ISO], [International Organization for Standardization],
  [DKMS], [Dynamic Kernel Module Support: builds modules for every installed kernel], [KASAN], [Kernel address sanitizer],
  [DMA], [Direct memory access], [MQTT], [Message protocol for telemetry (ISO/IEC 20922)],
  [FFT], [Fast Fourier transform], [RMS], [Root mean square],
  [FIFO], [First-in, first-out memory], [SPI], [Serial peripheral interface],
  [IIO], [Industrial I/O subsystem of Linux], [TLS], [Transport layer security],
  caption: [Abbreviations])

== Reference documents <references>

#tbl((12mm, 44mm, 1fr), ([No.], [Document], [Title]),
  [\[1\]], [Raspberry Pi documentation], [Configuration, chapters config.txt, SPI and device trees, December 2026],
  [\[2\]], [ST DS12569], [IIS3DWB data sheet, Rev 8, July 2025],
  [\[3\]], [ISO 20816-3], [Mechanical vibration. Measurement and evaluation of machine vibration. Part 3: Industrial machines with operating speeds between 120 r/min and 30 000 r/min. Second edition, October 2026],
  [\[4\]], [Linux kernel], [Documentation of the subsystems IIO, SPI and regmap, version 6.18],
  caption: [Reference documents])

= System overview

== Task

Bearings, couplings and foundations of machines rarely fail without a sign. Unbalance and looseness raise the overall vibration. A damaged bearing produces short impacts at a rate that depends on its geometry, often long before the overall vibration changes. The Machine Condition Monitor measures the vibration of one bearing housing in three axes, recognizes both kinds of change, and reports them over the network.

== Architecture

The sensor is connected directly to the Raspberry Pi. It collects the samples in its own memory, so that Linux has to react only about 200 times per second instead of 26 667 times.

#fig(canvas(160, 54,
  zone(0, 0, 32, 54, [Sensor]), zone(46, 0, 114, 54, [Raspberry Pi 4 B, Linux]),
  nd(3, 11, 26, 34, [*IIS3DWB* \ 3 axes \ 26 667 Hz \ #v(1mm) memory for \ 512 samples]),
  nd(50, 11, 30, 13, [*SPI0* \ `spi-bcm2835`, DMA], fill: white), nd(50, 32, 30, 13, [*GPIO25* \ interrupt], fill: white),
  nd(88, 11, 30, 34, [*Kernel driver* \ `iis3dwb` \ #v(1mm) time stamps, \ IIO buffer]),
  nd(128, 11, 28, 13, [*Service* `mcmd` \ analysis, alarms]), nd(128, 32, 28, 13, [*MQTT*, system log], fill: white),
  ar((29, 17.5), (50, 17.5), both: true), lbl(32, 12.6, 14, [10 MHz]), ar((29, 38.5), (50, 38.5)), lbl(32, 33.6, 14, [INT1]),
  ar((80, 17.5), (88, 17.5), both: true), ar((80, 38.5), (88, 38.5)), ar((118, 17.5), (128, 17.5)), ar((142, 24), (142, 32)),
), [Architecture], label: <fig-architecture>)

#tbl((36mm, 34mm, 1fr), ([Component], [Folder], [Task]),
  [Kernel driver], [`linux/driver/`], [Operates the sensor, reconstructs the time of every sample, provides an IIO device],
  [Overlay], [`linux/overlay/`], [Connection of the sensor to SPI0 and to the interrupt],
  [Binding], [`linux/bindings/`], [Formal description of the device tree node],
  [Service], [`service/`], [Vibration analysis, alarms, MQTT, supervision],
  [Packages], [`debian/`], [Installation on Raspberry Pi OS],
  [Yocto layer], [`yocto/meta-mcm/`], [Recipes for an own image],
  caption: [Components])

== Key figures

#tbl((52mm, 48mm, 1fr), ([Property], [Value], [Origin]),
  [Sampling rate], [26 667 Hz per axis], [Nominal rate of the sensor],
  [Measuring range], [±16 g], [Set by the service; the driver supports 2, 4, 8 and 16 g],
  [Resolution at ±16 g], [0.488 mg], [\[2\]],
  [Frequency range of the sensor], [0 to 6 kHz (±3 dB)], [\[2\]],
  [Interrupts], [208 per second], [Watermark of 128 samples],
  [Data rate on SPI], [187 kB/s, 15 % of the bus time], [Calculated for 10 MHz],
  [Tolerated delay of Linux], [14.4 ms without loss], [384 free samples after the interrupt],
  [Evaluation window], [32 768 samples, 1.23 s], [`WINDOW`],
  [Resolution of the spectrum], [0.81 Hz], [Rate divided by window],
  [Severity], [RMS velocity, 10 to 1000 Hz], [\[3\]],
  [Error of the sample time], [below 20 µs, with a drifting sensor below 1 ms], [Clock test after 5 s, @tab-clock],
  caption: [Key figures], label: <tab-key>)

== Data path and buffers

#fig(canvas(160, 38,
  nd(6, 6, 38, 14, [*Memory of the sensor* \ 512 samples]), nd(62, 6, 38, 14, [*IIO buffer* \ 32 768 samples]), nd(118, 6, 38, 14, [*Window of the service* \ 32 768 samples]),
  ar((44, 13), (62, 13)), ar((100, 13), (118, 13)),
  lbl(44, 7.5, 18, [every 4.8 ms]), lbl(100, 7.5, 18, [every 77 ms]),
  lbl(6, 23, 38, [*19.2 ms*], size: 11pt, color: blue), lbl(62, 23, 38, [*1.23 s*], size: 11pt, color: blue), lbl(118, 23, 38, [*1.23 s*], size: 11pt, color: blue),
  lbl(3, 30, 44, [covers the reaction time of the driver]), lbl(59, 30, 44, [covers the evaluation and other programs]), lbl(115, 30, 44, [one evaluation]),
), [Buffers and the time they cover], label: <fig-buffers>)

The first buffer is the critical one: only the kernel itself has to react within 14.4 ms, not a program. If it does not succeed, the loss is detected and reported, see @loss.

= Hardware

== Board and sensor

The system runs on a Raspberry Pi 4 B with the BCM2711. The sensor is an IIS3DWB, for example on the evaluation kit STEVAL-MKI208V1K, whose small sensor board is connected with a cable.

#tbl((58mm, 1fr), ([Property of the IIS3DWB], [Value (\[2\])]),
  [Axes, output], [3 axes, 16 bits, SPI up to 10 MHz],
  [Output rate], [26.7 kHz],
  [Frequency response], [flat from 0 to 6 kHz (±3 dB point)],
  [Noise density], [75 µg/√Hz with three axes],
  [Range], [±2, ±4, ±8, ±16 g],
  [Sensitivity], [0.061, 0.122, 0.244, 0.488 mg per digit],
  [Memory (FIFO)], [3 KB, 512 samples of three axes],
  [Turn-on time], [10 ms],
  [Supply], [2.1 to 3.6 V, 1.1 mA],
  [Temperature], [−40 to +105 °C],
  caption: [Sensor])

#note[The data sheet recommends to switch the sensor off when it is not needed if it is often operated above 50 °C, in order to extend its lifetime. The driver switches it off as soon as the buffer is disabled.]

== Connection

#tbl((36mm, 24mm, 26mm, 1fr, 32mm), ([Signal], [Header pin], [GPIO], [Function], [Sensor pin]),
  [3.3 V], [17], [], [Supply], [VDD, VDD_IO],
  [Data to the sensor], [19], [GPIO10], [SPI0_MOSI], [SDI],
  [Ground], [20], [], [Supply], [GND],
  [Data from the sensor], [21], [GPIO9], [SPI0_MISO], [SDO],
  [Interrupt], [22], [GPIO25], [Input with pull-down], [INT1],
  [Clock], [23], [GPIO11], [SPI0_SCLK], [SPC],
  [Chip select], [24], [GPIO8], [SPI0_CE0_N], [CS],
  caption: [Connection of the sensor], label: <tab-pins>)

INT1 of the sensor is an input with a pull-down resistor while the sensor starts. The Raspberry Pi also has a pull-down on GPIO25, so the line is low at any time when nothing drives it (DD-11).

== Clock of SPI0 <spi-clock>

SPI0 divides the core clock of the BCM2711 by an even number. The core clock normally changes between 200 and 500 MHz with the load (\[1\]). The kernel driver reads it only once, when it starts. Both cases cause a problem:

#tbl((1fr, 26mm, 34mm, 34mm), ([Core clock when the driver starts], [Divider], [SPI clock at 200 MHz], [SPI clock at 500 MHz]),
  [500 MHz], [50], [4 MHz], [10 MHz],
  [200 MHz], [20], [10 MHz], text(fill: red, weight: "bold")[25 MHz],
  caption: [SPI clock for a requested speed of 10 MHz])

In the second case the sensor would be operated with 2.5 times its highest clock. The setting `core_freq_fixed=1` in `config.txt` keeps the core clock at 500 MHz. It is part of the installation (DD-10).

== Timing on the bus <timing>

SPI works in mode 3 (clock idles high, data valid on the rising edge). At 10 MHz:

#tbl((1fr, 34mm, 34mm), ([Transfer], [Bytes], [Time]),
  [Fill level, before and after the data], [2 × 3], [5 µs],
  [Address and 128 samples of 7 bytes], [897], [718 µs],
  [Sum per interrupt], [903], [722 µs],
  [Share of the 4.8 ms between two interrupts], [], [15 %],
  caption: [Timing on the bus, calculated without the pauses of the controller])

Transfers of 96 bytes and more use DMA, so the processor is free during this time.

#fig(canvas(160, 40,
  place(top + left, dx: 0mm, dy: 12mm, rect(width: 37.5mm, height: 9mm, fill: sky, stroke: 0.7pt + blue)), place(top + left, dx: 37.5mm, dy: 12mm, rect(width: 5.6mm, height: 9mm, fill: blue)), place(top + left, dx: 43.1mm, dy: 12mm, rect(width: 106.9mm, height: 9mm, fill: rgb("#FDF2E9"), stroke: 0.7pt + orange)),
  lbl(0, 14.6, 37.5, [memory fills, 4.8 ms], color: ink), lbl(43, 14.6, 107, [reserve: 14.4 ms from the interrupt until samples are lost], color: ink),
  ar((37.5, 4), (37.5, 12), color: orange), lbl(38.5, 3, 40, [interrupt: 128 samples], at: left, color: ink), ar((40.3, 29), (40.3, 21), color: blue), lbl(41.5, 26.5, 70, [normal case: transfer of 0.7 ms], at: left, color: ink), ar((150, 29), (150, 21), color: red), lbl(117, 26.5, 31, [memory full], at: right, color: red),
  lbl(-4, 33, 8, [0]), lbl(33.5, 33, 8, [4.8]), lbl(144, 33, 12, [19.2 ms]),
), [Time budget of the driver], label: <fig-budget>)

= Linux kernel driver

== Overview

`iis3dwb` is a driver for the SPI bus that registers an IIO device with the name `iis3dwb`. It needs Linux 6.18 or later. The code consists of the driver (`iis3dwb.c`) and the reconstruction of the time (`sample_clock.h`).

== Interface

The device is found under `/sys/bus/iio/devices/iio:deviceN`, with the data at `/dev/iio:deviceN`.

#tbl((58mm, 14mm, 1fr), ([Attribute], [Access], [Meaning]),
  [`name`], [r], [`iis3dwb`],
  [`sampling_frequency`], [r], [Rate of this sensor according to its factory calibration, nominal 26667 Hz],
  [`in_accel_x_raw`, `_y_`, `_z_`], [r], [One measurement in digits; `EBUSY` while the buffer is on],
  [`in_accel_scale`], [r/w], [m/s² per digit; `EBUSY` for writing while the buffer is on],
  [`in_accel_scale_available`], [r], [`0.000598206 0.001196411 0.002392823 0.004785645`],
  [`in_temp_raw`, `_offset`, `_scale`], [r], [Temperature: (raw + offset) · scale in millidegrees Celsius; also available while the buffer is on],
  [`scan_elements/in_accel_x_en`, …], [r/w], [Selects the channels for the buffer],
  [`current_timestamp_clock`], [r/w], [Clock of the time stamps, for example `monotonic`],
  [`buffer/length`], [r/w], [Size of the buffer in samples],
  [`buffer/watermark`], [r/w], [Samples after which a waiting program is woken],
  [`buffer/hwfifo_watermark`], [r], [Samples after which the sensor raises its interrupt, 32 to 128],
  [`buffer/enable`], [r/w], [Starts and stops the stream],
  caption: [Attributes of the IIO device])

With all channels on, an element of the buffer has 16 bytes: three signed 16-bit values, 2 bytes without meaning and the 64-bit time in nanoseconds.

#layout-32([Element of the IIO buffer, 16 bytes, little endian], (
  ("0x00", (("y", 31, 16), ("x", 15, 0))),
  ("0x04", (("reserved", 31, 16), ("z", 15, 0))),
  ("0x08", (("time stamp, bits 31 to 0", 31, 0),)),
  ("0x0C", (("time stamp, bits 63 to 32", 31, 0),))))

#note[`poll()` reports nothing when an IIO device disappears; only `read()` returns `ENODEV`. A program must therefore not wait without a time limit.]

== Configuration of the sensor

#tbl((40mm, 30mm, 1fr), ([Register], [Value], [Effect]),
  [`WHO_AM_I` (`0x0F`)], [reads `0x7B`], [Identification],
  [`CTRL3_C` (`0x12`)], [`0x01`, then `0x44`], [Reset; then block update and automatic address increment],
  [`CTRL4_C` (`0x13`)], [`0x04`], [I²C interface off],
  [`INTERNAL_FREQ_FINE` (`0x63`)], [read], [Deviation of the sampling rate in steps of 0.15 %],
  [`CTRL1_XL` (`0x10`)], [`0xA0` + range], [Sampling at 26.7 kHz],
  [`FIFO_CTRL1` (`0x07`)], [32 to 128], [Watermark],
  [`FIFO_CTRL3` (`0x09`)], [`0x0A`], [Acceleration is written to the memory at full rate],
  [`INT1_CTRL` (`0x0D`)], [`0x08`], [INT1 is active while the watermark is reached],
  [`FIFO_CTRL4` (`0x0A`)], [`0x00`, then `0x06`], [Memory is emptied; then continuous mode],
  caption: [Configuration of the sensor])

The range bits do not follow the order of the ranges: 2 g is `00`, 16 g is `01`, 4 g is `10` and 8 g is `11`. After the sensor is switched on, the driver waits 12 ms before it uses values, because the turn-on time is 10 ms.

This sequence is repeated before every use (DD-09). Between two uses the sensor is switched off.

== Reading the samples

#fig(sequence(([Sensor], [Interrupt], [Thread], [Program]), (
  (0, 1, [INT1: 128 samples]),
  (1, 2, [time of the interrupt]),
  (2, 0, [fill level?]),
  (0, 2, [n samples, no overrun]),
  (2, 0, [read n · 7 bytes]),
  (0, 2, [data]),
  (2, 0, [fill level?]),
  (0, 2, [no overrun meanwhile]),
  (2, 3, [n samples with time stamps]),
), gap: 7.6), [One interrupt])

The interrupt handler only stores the time. The work is done in a thread of the kernel, which may wait for the bus. The interrupt line stays masked until the thread has finished.

Each word of the memory has 7 bytes: a tag and three axes. The thread checks all tags before it passes on anything. The address counter of the sensor wraps around within the word, so one transfer reads all samples.

== Loss of samples and errors <loss>

#tbl((52mm, 1fr, 32mm), ([Cause], [Reaction], [Counter]),
  [Memory of the sensor was full before or during the transfer], [All samples in the memory are discarded, the numbering of time starts again (DD-08)], [`overruns`],
  [Transfer fails], [Data are discarded, new attempt after 10 ms], [`errors`],
  [Fill level or tag makes no sense, for example because of a loose wire], [Data are discarded, new attempt after 10 ms], [`errors`],
  [IIO buffer is full because the program does not read], [Samples are lost; the gap is visible in the time stamps], [none],
  caption: [Loss of samples and errors])

After every loss the time stamps show a gap. The service never calculates a spectrum over a gap, because the jump would show frequencies that do not exist.

The pause of 10 ms after an error is necessary because the interrupt has a level: with a broken data line and a working interrupt line, the thread would otherwise occupy one processor completely.

== Start, stop and removal

The interrupt is enabled only while the buffer is on. `iis3dwb_buffer_predisable()` first disables it, which waits for a running thread, and then takes the lock and switches the sensor off. The order matters: the thread takes the same lock.

All resources are managed by the kernel and released in reverse order. When the driver is removed, the IIO core stops the stream first, and a program that waits for data gets `ENODEV`.

One mutex protects the configuration, the clock and the statistics. The time of the interrupt needs no protection, because the interrupt is masked while the thread runs.

== Time of the samples <clock>

The interrupt comes with a known sample: the one that reached the watermark. The processor notices it after a delay of normally some microseconds, but of several milliseconds when interrupts are blocked or the thread is still busy. The algorithm uses one property: _an interrupt can be late, but never early._ The interrupts with the smallest delay therefore show the true time best.

Time is modelled as a straight line over the running number $i$ of the samples:

$ t(i) = t_0 + (i - i_0) dot T_"step" $

+ $T_"step"$ starts with the calibrated rate that the sensor reports (DD-13).
+ In a window of one second, the smallest difference between interrupt and $t(i)$ is searched separately in the first and in the second half: $d_1$ and $d_2$.
+ The difference between the halves is an error of the period: $ Delta T = (d_2 - d_1) / (n \/ 2) $
+ The value of the second half is the remaining error of the time. It is corrected evenly over the next window, so that the time never jumps.
+ A period that deviates by more than 5 % from the calibrated value cannot come from the sensor. The system was too busy, and the measurement of this window is discarded.

The first windows are shorter (1/4 and 1/2 s) and are applied completely. Later windows change the period by a quarter of the measured error. After lost samples the time starts again, but the learned period is kept.

#fig(image("/build/manuals/clock.svg", width: 100%), [Error of the sample time#detail[ with a sensor that is 0.07 % off its calibration and a system that stalls for 12 ms every 1.7 s]], label: <fig-clock>)

#tbl((1fr, 26mm, 30mm, 30mm), ([Scenario, 120 s], [Largest error in the first 5 s], [Largest error after that], [Largest error of the period]),
  [Quiet system], [7 µs], [6 µs], [below 1 ppm],
  [Sensor 3 % fast, calibrated], [176 µs], [13 µs], [6 ppm],
  [Sensor 3 % slow, calibrated], [173 µs], [6 µs], [2 ppm],
  [Sensor 3 % fast, not calibrated], [7.2 ms], [135 µs], [121 ppm],
  [Rate of the sensor drifts by ±0.2 % within 60 s], [298 µs], [828 µs], [904 ppm],
  [Busy system, 1 ms late on average], [307 µs], [124 µs], [35 ppm],
  [Overloaded system, 2 ms late on average, 10 overruns], [450 µs], [5.9 ms], [153 ppm],
  [Stalls of 10 ms every 0.5 s], [138 µs], [11 µs], [3 ppm],
  [Stalls of 50 ms every 1.7 s, 70 overruns], [110 µs], [187 µs], [7 ppm],
  caption: [Accuracy of the sample time, clock test (`linux/tests/clock`)], label: <tab-clock>)

In the QEMU test with the real driver, the error stays below 20 µs: from the first sample on with a calibrated sensor, and after 3 s with a sensor that is 1 % off without reporting it.

== Statistics

The file `statistics` in `/sys/kernel/debug/iio/iio:deviceN/` shows the state of the stream since the driver was loaded. In the same folder, `direct_reg_access` reads and writes single registers of the sensor.

#tbl((30mm, 1fr), ([Field], [Meaning]),
  [`samples`], [Samples delivered],
  [`overruns`], [Overflows of the sensor memory],
  [`errors`], [Failed transfers and nonsensical data],
  [`period_ns`], [Estimated sampling period in ns; nominal 37 499],
  caption: [Statistics of the driver])

== Messages in the kernel log

#tbl((78mm, 1fr), ([Message], [Meaning]),
  [`no IIS3DWB: identity 0x..`], [Another chip, or no connection (`0x00`, `0xff`)],
  [`sensor does not respond`], [No device is created],
  [`INT1 needs an active high level interrupt`], [Wrong entry in the device tree],
  [`samples lost, system too busy`], [The memory of the sensor was full],
  [`cannot read samples: ..`], [Error on the bus],
  caption: [Messages of the driver])

= Monitoring service

== Overview

`mcmd` is a program in C without dependencies other than the MQTT library `libmosquitto`. It reads the IIO device, evaluates windows of 32 768 samples and publishes the results.

#fig(canvas(160, 60,
  nd(0, 22, 24, 13, [Window \ 1.23 s \ per axis]), nd(34, 22, 26, 13, [Remove mean, \ Hann window, \ FFT]),
  nd(70, 2, 30, 13, [Divide by 2πf, \ sum 10 to 1000 Hz]), nd(70, 22, 30, 13, [Band 2 to 6 kHz, \ envelope]), nd(70, 42, 30, 13, [RMS, peak, \ kurtosis]),
  nd(110, 22, 24, 13, [FFT, lines at \ the bearing rates]), nd(138, 2, 22, 13, [*Severity* \ mm/s, zone], fill: white), nd(138, 22, 22, 13, [*Bearing* \ four indicators], fill: white), nd(138, 42, 22, 13, [*Acceleration* \ m/s²], fill: white),
  ar((24, 28.5), (34, 28.5)), ar((60, 28.5), (70, 28.5)), ar((65, 28.5), (65, 8.5), (70, 8.5)), ar((12, 35), (12, 48.5), (70, 48.5)),
  ar((100, 28.5), (110, 28.5)), ar((134, 28.5), (138, 28.5)), ar((100, 8.5), (138, 8.5)), ar((100, 48.5), (138, 48.5)),
), [Processing of one window])

== Severity

The severity is the RMS value of the vibration velocity between 10 and 1000 Hz. The sensor measures acceleration $a$. For a sine wave, integration is a division by $2 pi f$, so the velocity is calculated in the spectrum:

$ v_"rms" = sqrt(2 / (N dot sum_n w_n^2) dot sum_(k: 10 "Hz" <= f_k <= 1000 "Hz") abs(X_k)^2 / (2 pi f_k)^2) $

$X_k$ is the Fourier transform of the window after subtraction of the mean, $w_n$ is the Hann window, and the window has $N = 32768$ samples. The largest value of the three axes determines the zone.

#fig(image("/build/manuals/response.svg", width: 100%), [Frequency response of the severity value#detail[, calculated with the code of the service]], label: <fig-response>)

Between 12 and 980 Hz the value is exact within 0.3 %. At the lower edge the Hann window spreads a line over the limit: a vibration at 10 Hz is measured with about 60 % of its velocity, from 11.3 Hz on with 100 %.

#caution[The rotation of machines below about 700 r/min lies under this edge and is not measured completely. For machines below 600 r/min, a lower limit of 2 Hz is commonly used, which this version does not support.]

== Zones

#tbl((16mm, 1fr, 44mm), ([Zone], [Meaning], [Limit in the example configuration]),
  [A], [Like a new machine], [below 1.4 mm/s],
  [B], [Acceptable for long-term operation], [1.4 to 2.8 mm/s],
  [C], [Only for a limited time; plan a repair], [2.8 to 4.5 mm/s],
  [D], [The vibration can damage the machine], [above 4.5 mm/s],
  caption: [Zones])

The limits depend on the size, the type and the foundation of the machine. The values above are an example. They have to be replaced by the limits of the edition of \[3\] that applies to the machine, or by those of its manufacturer.

== Bearing diagnosis

=== Rates of the defects

A defect on a part of the bearing causes an impact each time a rolling element passes it. With $n$ rolling elements of diameter $d$ on the pitch diameter $D$, contact angle $alpha$, shaft rate $f_r$ and $q = d / D dot cos alpha$:

#tbl((34mm, 1fr, 40mm), ([Damaged part], [Rate], [Factor for a 6205 bearing]),
  [Outer race], [$ f_"outer" = n / 2 dot f_r dot (1 - q) $], [3.585],
  [Inner race], [$ f_"inner" = n / 2 dot f_r dot (1 + q) $], [5.415],
  [Rolling element], [$ f_"ball" = D / d dot f_r dot (1 - q^2) $], [4.714],
  [Cage], [$ f_"cage" = 1 / 2 dot f_r dot (1 - q) $], [0.398],
  caption: [Rates of bearing defects])

The rate of the rolling element is twice its rotation, because a defect on it hits both races in every turn.

=== Envelope

+ From the spectrum of the window, only the positive frequencies in the band (default 2 to 6 kHz) are kept and doubled.
+ The inverse transform gives a complex signal whose magnitude is the envelope: it follows the strength of the ringing, not the ringing itself.
+ The shape of the Hann window is subtracted from the envelope, and the result is transformed again.
+ For each rate and its second and third harmonic, the highest line within ±2 % is divided by the median of the lines around it. Rolling elements slip, therefore the tolerance.
+ The indicator is the _median_ of the three ratios (DD-16).

#fig(image("/build/manuals/envelope.svg", width: 100%), [Spectrum of the envelope#detail[ of a sound bearing and of a bearing with a damaged outer race at 1480 r/min (test signals)]], label: <fig-envelope>)

=== Sensitivity

The indicator is close to 2 for a sound bearing. In 400 evaluations of test signals for sound bearings, the highest value was 2.8. @fig-sensitivity shows how it rises with the strength of the impacts.

#fig(image("/build/manuals/sensitivity.svg", width: 100%), [Sensitivity of the bearing indicator#detail[ to the strength of the impacts (test signal, impacts ring at 4.5 kHz)]], label: <fig-sensitivity>)

With the limits 5 and 10, a warning is given when the impacts are about 1.5 times as high as the RMS value of the background vibration, and an alarm at about 2.4 times. These numbers are valid for the test signals. Check the limits with recordings of the machine.

== Alarms

A new level is accepted only after it has been seen in `confirm` consecutive windows. To leave a level, the value must also fall 10 % below its limit.

#fig(canvas(150, 34,
  nd(0, 8, 34, 14, [*Level n* \ is reported]), nd(58, 8, 34, 14, [*Candidate* \ counted]), nd(116, 8, 34, 14, [*Level m* \ is reported]),
  ar((34, 12), (58, 12)), lbl(34, 4, 24, [other level \ measured]), ar((92, 15), (116, 15)), lbl(92, 7, 24, [`confirm` times \ in a row]),
  ar((58, 18), (34, 18)), lbl(34, 20, 24, [level n again]), ar((133, 22), (133, 30), (17, 30), (17, 22)), lbl(55, 26, 40, [level m becomes level n]),
), [Change of an alarm level])

With the default of 5 windows, a change is reported after about 6 s. A single impact, for example from work on the machine, does not cause an alarm.

== Publication

Every message is written to the standard output, which systemd stores in the system log. If a broker is configured, it is also sent to the topic `<topic>/<machine>/<name>`. The content is JSON.

#tbl((24mm, 20mm, 18mm, 1fr), ([Name], [Quality of service], [Retained], [Content]),
  [`condition`], [0], [no], [Measured values of every window],
  [`event`], [1], [yes], [Change of a zone or of a bearing indicator],
  [`status`], [1], [yes], [`running`, `no_data` with the reason, `stopped`],
  [`online`], [1], [yes], [`true` or `false`; the broker sends `false` if the monitor disappears],
  caption: [Messages])

The library reconnects by itself, but only a connection that has been established before. The service therefore repeats the first attempt every 5 s. While the broker cannot be reached, up to 1000 messages wait in memory.

== Reaction to errors

#tbl((52mm, 1fr), ([Situation], [Reaction]),
  [Device missing or disappeared], [Status `no_data` with the reason, new attempt every second],
  [No data for 5 s], [The stream is stopped and started again],
  [Gap of more than 1 ms in the time stamps], [Window is discarded, counter `gaps` rises],
  [Error in the configuration], [Program ends with file, line and reason],
  [Program hangs for 20 s], [systemd starts it again],
  caption: [Reaction to errors])

== Protection

The unit `service/config/mcmd.service` restricts the service: read-only file system, no capabilities, only the IIO devices, only IP and local sockets. A user name for the broker is accepted only with `ca_file`, that is with TLS. The password is in a separate file.

= Device tree, packages and image

== Overlay and binding

`linux/overlay/mcm-overlay.dts` is loaded by the firmware of the Raspberry Pi. It enables SPI0, replaces the general device `spidev0.0` by the sensor, and configures GPIO25 as an input with pull-down.

#tbl((30mm, 30mm, 1fr), ([Parameter], [Default], [Meaning]),
  [`int_pin`], [25], [GPIO that is connected to INT1],
  [`speed`], [10000000], [SPI clock in Hz],
  caption: [Parameters of the overlay, for example `dtoverlay=mcm,int_pin=24`])

`linux/bindings/st,iis3dwb.yaml` describes the node of the sensor formally. The kernel tools check it and its example.

== Debian packages

#tbl((34mm, 1fr), ([Package], [Content]),
  [`iis3dwb-dkms`], [Source of the driver; DKMS builds it for every installed kernel, also after updates. Overlay `mcm.dtbo`, which the package copies to `/boot/firmware/overlays`.],
  [`mcmd`], [Service, configuration `/etc/mcmd.conf` and systemd unit; the service is enabled],
  caption: [Packages])

The driver is loaded automatically: the kernel finds it by the entry `st,iis3dwb` in the device tree.

== Yocto layer

`meta-mcm` is a layer for Yocto 6.0 "wrynose" on top of `meta-raspberrypi`. It builds the sources of the same checkout for the machine `raspberrypi4-64`.

#tbl((52mm, 1fr), ([Recipe], [Result]),
  [`iis3dwb_1.0.bb`], [Kernel module],
  [`mcm-overlay_1.0.bb`], [Overlay for the boot partition],
  [`rpi-config_git.bbappend`], [`dtoverlay=mcm` and `core_freq_fixed=1` in `config.txt`],
  [`mcmd_1.0.bb`], [Monitoring service, its configuration and the systemd unit],
  [`mcm-image.bb`], [Image with the parts above and an SSH server],
  caption: [Recipes])

== Tested versions

#tbl((62mm, 1fr), ([Item], [Version]),
  [Kernel of the driver tests], [Raspberry Pi kernel, branch `rpi-6.18.y`, commit `ba32401d1`, 6.18.70],
  [Kernel of the system test], [Package of Raspberry Pi OS, 6.18.65+rpt-rpi-v8],
  [Userland of the system test], [Debian 13 "trixie", systemd 257, GCC 14.2, DKMS 3.2],
  [BitBake, OpenEmbedded, `meta-raspberrypi`], [2.18, branch `wrynose`],
  [QEMU], [8.2],
  caption: [Tested versions])

= Design decisions <decisions>

This chapter records the decisions that shaped the system: the problem, the choice, what else was considered, and what follows from it.

== System

#decision("DD-01", "Linux alone, without a microcontroller", [26 667 samples per second must be collected without gaps. The Raspberry Pi 4 B has no processor core for real-time work.],
  [The sensor is connected directly to the Raspberry Pi. Its memory bridges 19 ms, and the kernel has to react within 14.4 ms.],
  [- Microcontroller between sensor and Raspberry Pi: hundreds of milliseconds of reserve, but a second board, a second firmware and a protocol.
  - Real-time kernel (PREEMPT_RT): shorter worst-case delays, but not the standard kernel of Raspberry Pi OS.],
  [No additional hardware. A system that is blocked for longer than 14.4 ms loses samples; this is detected and the window is discarded.])

#decision("DD-02", "Sensor IIS3DWB", [Bearing defects show at several kilohertz; common low-cost accelerometers end below 2 kHz.],
  [IIS3DWB with a flat response up to 6 kHz, digital output and a FIFO.],
  [- Low-cost accelerometer with 3.2 kHz output rate: sufficient for the severity only.
  - Piezoelectric sensor (IEPE): higher bandwidth, but needs a current supply, an analog front end and a converter.],
  [Bandwidth ends at 6 kHz, which limits the band of the bearing diagnosis (DD-17).])

#decision("DD-03", "Kernel driver with the standard interface IIO", [Programs need the samples with time stamps, scaling and buffering. Linux 6.18 has no driver for this sensor.],
  [Own driver that registers an IIO device.],
  [- Access from a program with `spidev`: the program would have to react within 14.4 ms and would see the interrupt much later than the kernel.
  - Extension of the existing driver `st_lsm6dsx`: made for inertial modules with a gyroscope and much lower rates; its handling of time and memory does not fit.
  - Own character device: a new interface that nobody else supports.],
  [Programs written for IIO devices can use the sensor. Scaling, channel selection, buffering and time clocks are provided by the kernel.])

== Driver

#decision("DD-04", "Interrupt after 128 samples", [Reading every sample separately would need 26 667 interrupts per second.],
  [The sensor raises its interrupt when 128 samples are stored. A program can choose 32 to 128 with `buffer/watermark`.],
  [- 256 samples: half as many interrupts, but only 9.6 ms of reserve.
  - Timer instead of the interrupt: no wire for INT1, but no exact time of a sample either.],
  [208 interrupts per second and 14.4 ms of reserve.])

#decision("DD-05", "Level interrupt", [New samples arrive while the thread is still reading. The watermark can be reached again before it is done.],
  [INT1 is used as an active high level. The driver refuses any other type.],
  [- Rising edge: if the level does not fall below the watermark, no further edge comes, and the stream stops for ever.],
  [No interrupt can be missed. A line that stays active needs a pause after errors (@loss).])

#decision("DD-06", "Register map for settings, own transfer for data", [The driver needs single registers and bursts of up to 3584 bytes.],
  [`regmap` for all registers, a prepared SPI message with its own aligned buffer for the burst.],
  [- `regmap` for everything: allocates and copies a buffer for every burst.
  - Own functions for everything: more code, and no register access for debugging.],
  [The controller writes the samples directly into the memory of the driver by DMA.])

#decision("DD-07", "Fill level read before and after the data", [The thread can be held up between reading the fill level and reading the data. If the memory overflows in this time, the burst starts with newer samples than expected.],
  [After the burst the driver reads the status again. If it shows an overrun, the burst is discarded.],
  [- Status before the burst only: was built first. The test with a stalled transfer showed a gap without any report.],
  [Three bytes more per interrupt. A gap can no longer remain unnoticed.])

#decision("DD-08", "Discard the rest after an overrun", [The sensor reports an overrun, but not how many samples are missing.],
  [The memory is emptied and the stream goes on with new samples.],
  [- Keep the 512 samples: the gap could be shorter than a millisecond and would be invisible in the time stamps.
  - Time stamps of the sensor in its memory: exact, but they use memory and bus time for a case that should not occur.],
  [The gap is 19 ms long at least, and the service always recognizes it.])

#decision("DD-09", "Complete setup at every start", [A sensor that loses its supply for a moment forgets its settings. It still answers, but delivers nothing.],
  [Identification, reset and all settings are repeated whenever the sensor is used.],
  [- Setup once when the driver is loaded: after a loose contact only a restart of the system would help.],
  [A start takes about 15 ms. The service only has to switch the buffer off and on to recover.])

#decision("DD-10", "Fixed core clock", [The clock of SPI0 follows the core clock of the chip, which changes with the load (@spi-clock).],
  [`core_freq_fixed=1` in `config.txt`.],
  [- Lower SPI speed: with 4 MHz the limit of the sensor is kept in all cases, but if the divider was calculated at 500 MHz, the clock drops to 1.6 MHz and a burst takes 4.5 of 4.8 ms.
  - Another SPI controller: all controllers of the BCM2711 use the core clock.],
  [The SPI clock is always 10 MHz. The chip needs slightly more power when idle.])

#decision("DD-11", "Pull-down on the interrupt line", [A loose wire must not cause interrupts, and INT1 must be low while the sensor starts.],
  [The overlay switches the pull-down resistor of GPIO25 on.],
  [- No resistor: the open line picks up interference.
  - Pull-up: would disturb the start of the sensor.],
  [Without the wire no data arrive. The service reports this after 5 s.])

== Time and analysis

#decision("DD-12", "Sample time from the earliest interrupts", [An interrupt is noticed after an unknown delay, and the rate of the sensor is inaccurate.],
  [Straight line through the interrupts with the smallest delay in each half of a one-second window, see @clock.],
  [- Time of each interrupt: errors of up to 14 ms when the system stalls (@fig-clock), and jumps between the blocks.
  - Common method of other drivers, an average over the last intervals: late interrupts change the result.],
  [Error below 20 µs in normal operation.])

#decision("DD-13", "Factory calibration as the starting value", [The rate of the sensor may deviate by several percent. Learning it takes seconds.],
  [The driver reads `INTERNAL_FREQ_FINE` and starts with the corrected rate.],
  [- Nominal rate: with a sensor that is 1 % off, the error in the first quarter of a second is 2.5 ms.],
  [Exact time stamps from the first sample on. A program sees the true rate in `sampling_frequency`.])

#decision("DD-14", "Window of 32 768 samples", [The lines of the inner race and of other parts must be separated, and results are expected within seconds.],
  [32 768 samples, 1.23 s, with a Hann window and without overlap.],
  [- 16 384: resolution 1.6 Hz, too coarse for slow shafts.
  - 65 536: twice the delay and memory.],
  [Resolution 0.81 Hz. One result every 1.23 s.])

#decision("DD-15", "Integration in the spectrum", [The severity needs velocity, the sensor delivers acceleration.],
  [Division by 2πf in the spectrum, sum from 10 to 1000 Hz.],
  [- Integration of the signal: drifts because of the smallest offset and needs steep filters.],
  [One transform serves the severity and the envelope. The edge at 10 Hz is about 1 Hz wide (@fig-response).])

#decision("DD-16", "Median of three harmonics", [A single line at a defect rate can be a coincidence: with a 6205 bearing, the third harmonic of the outer race lies within 2 % of the second harmonic of the inner race.],
  [The indicator is the median of the ratios of the first three harmonics.],
  [- Geometric mean: was built first. In a test a damaged outer race also raised warnings for the inner race and the ball.
  - First harmonic only: a disturbance at this frequency would cause an alarm.],
  [Two of three harmonics must be present. Damage is assigned to the right part in all test cases.])

#decision("DD-17", "Band of 2 to 6 kHz for the envelope", [The band must contain the ringing of the housing and exclude the rotation.],
  [2 to 6 kHz as default, adjustable from 100 Hz to 13 kHz.],
  [- 4 to 10 kHz: the first default. The comparison with the data sheet showed that the sensor is specified only up to 6 kHz.
  - Automatic choice of the band: better for unknown machines, but harder to understand and to test.],
  [Suitable for typical housings. The best band has to be found with recordings of the machine.])

#decision("DD-18", "Confirmation and hysteresis of alarms", [A value close to a limit, or a blow with a hammer, must not produce a series of alarms.],
  [A level must be confirmed by consecutive windows, and is left only 10 % below the limit.],
  [- Average over time: delays large changes as well, and hides the actual value.],
  [Alarms come about 6 s later. Each change is reported once.])

== Service

#decision("DD-19", "Service in C with its own transform", [The service runs permanently on a small processor.],
  [C, one thread for the evaluation, a short FFT of its own, one external library for MQTT.],
  [- Python with NumPy: faster to write, but several times the memory and a larger image.
  - FFTW: faster, but a further dependency for one transform of fixed length.],
  [Small program that can be tested on the PC with sanitizers and recordings.])

#decision("DD-20", "MQTT with retained status", [Control systems must know at any time whether the monitor is working.],
  [MQTT with a last will, and retained messages for status and events.],
  [- HTTP interface: must be polled and needs a server on the device.
  - OPC UA or Modbus: common in plants, but larger or without events. Can be added by a gateway.],
  [A new subscriber sees the last state at once, also if the monitor is switched off.])

#decision("DD-21", "Strict configuration in a text file", [A typing error in a limit must not switch the monitoring off.],
  [Text file with sections; unknown names, wrong ranges and missing numbers stop the start with file and line.],
  [- JSON or YAML: need a library and are harder to edit by hand.
  - Ignoring unknown settings: errors remain unnoticed.],
  [The service does not start with a wrong file. The reason is in the log.])

#decision("DD-22", "Restricted service", [A device in a network can be attacked.],
  [systemd removes all rights that the service does not need. It may only open IIO devices. Passwords are only sent over TLS.],
  [- Own user without further limits: protects less.],
  [An error in the service cannot change the system. The unit must load the module `industrialio` first: systemd can only allow devices that the kernel already knows.])

== Installation

#decision("DD-23", "Debian packages with DKMS", [Raspberry Pi OS updates its kernel several times a year. A module fits only to one kernel.],
  [Two packages. DKMS builds the driver again after every kernel update.],
  [- Installation script: leaves files behind and does not survive a kernel update.
  - Ready-built module: works until the next update only.
  - Own kernel: the user would have to maintain it.],
  [The Raspberry Pi needs a compiler and the kernel headers.])

#decision("DD-24", "Linux 6.18 as the lowest version", [The interfaces of the IIO subsystem change between versions.],
  [The driver uses the interfaces of 6.18, and DKMS refuses older kernels.],
  [- Support for 6.12 as well: conditional code in several places for the previous version of Raspberry Pi OS.],
  [The code is the same as for the official kernel. Raspberry Pi OS with Debian 13 is required.])

#decision("DD-25", "Yocto layer as a second way", [For a series product, a small image that can be reproduced exactly is better than a general distribution.],
  [Layer `meta-mcm` on top of `meta-raspberrypi`, with the same sources.],
  [- Raspberry Pi OS only: simple, but contains hundreds of packages that nobody needs here.
  - Buildroot: smaller, but the update of single parts is harder.],
  [Two ways of installation, one source.])

#decision("DD-26", "Sensor model with the rules of the data sheet", [Faults such as a stalled bus or a loose wire are hard to produce on hardware, and wrong register values often go unnoticed.],
  [A model of the sensor in the kernel behaves like the data sheet demands, takes as long as the real bus, can fail on purpose, and counts every forbidden access.],
  [- Tests on the board only: late, and hardly any fault can be repeated.
  - Fixed answers instead of a model: do not find errors in the sequence or the timing.],
  [Errors in the model can hide errors in the code. The commissioning checks therefore complete the tests, see @commissioning-checks.])

= Verification <verification>

== Strategy

#tbl((34mm, 1fr, 48mm), ([Level], [What runs], [Test double]),
  [Clock], [`sample_clock.h` on the PC], [Sensor, delays],
  [Service], [Finished program on the PC and on arm64], [Sensor (recordings); the broker is Mosquitto],
  [Driver and service], [Real module and service in the Raspberry Pi kernel 6.18 with run-time checkers, in QEMU], [Sensor with bus and interrupt (module `iis3dwb_model`)],
  [Overlay], [Overlay applied to the device tree of the Raspberry Pi 4 B with its own tool], [none],
  [System], [Installed packages, original kernel of Raspberry Pi OS, systemd and MQTT broker, in QEMU], [Sensor with bus and interrupt],
  [Image], [Parsing and planning of all 5081 build steps with BitBake], [none],
  caption: [Levels of the tests])

The kernel for the driver tests is built with KASAN (memory errors), lockdep (deadlocks) and the check for sleeping in atomic context. After every test the kernel log is searched for their reports, and the model must not have counted a violation of the data sheet. The time in QEMU counts instructions, so that the results do not depend on the load of the PC. Programs on the PC run with the address and undefined-behavior sanitizers.

Faults were also built into the driver on purpose, to check that the tests find them. A missing settling time and a missing address increment each made more than half of the tests fail.

== Requirements

#tbl((13mm, 1fr, 72mm, 17mm), ([No.], [Requirement], [Evidence], [Status]),
  [R-01], [Continuous stream at 26.7 kHz], [`streams_without_gaps`], ok,
  [R-02], [Every loss is detected, counted and kept out of the analysis], [`an_overrun_is_counted_and_visible`, `test_gap_discards_the_window`], ok,
  [R-03], [Time stamps always increase; error below 0.2 ms from the start with a calibrated sensor], [Clock tests, `time_stamps_are_exact`], ok,
  [R-04], [Severity exact within 1 % from 12 to 990 Hz], [`velocity_of_a_sine`], ok,
  [R-05], [The damaged part of a bearing is named correctly], [`finds_the_damaged_part` (races and ball)], ok,
  [R-06], [No alarm for a sound bearing or a single impact], [`sound_bearing_gives_no_line`, `alarm_needs_confirmation_and_hysteresis`], ok,
  [R-07], [Recovery after a loose contact of the supply], [`a_sensor_that_lost_its_supply_can_be_started_again`, system test], ok,
  [R-08], [Broken wires and removal at any time do no harm], [`a_loose_wire_does_not_block_the_system`, `survives_parallel_use_and_unbinding`], ok,
  [R-09], [The sensor is used as the data sheet demands], [Sensor model: no violation in any test], ok,
  [R-10], [Results are delivered when the broker starts late or restarts], [`test_messages_survive_a_late_broker`], ok,
  [R-11], [Installation on Raspberry Pi OS without manual build], [System test: packages, DKMS, automatic loading], ok,
  [R-12], [No loss in continuous operation], [Commissioning checks 4 and 5], site,
  [R-13], [Accuracy with sensor and mounting], [Commissioning check 6], site,
  caption: [Requirements and evidence], label: <tab-requirements>)

Requirements marked "On site" have to be verified on each installation, see @commissioning-checks.

== Tests of the driver and the service in QEMU

#tbl((86mm, 1fr), ([Test], [Checks]),
  [`appears_with_its_attributes`], [Name, rate, limits of the watermark],
  [`reads_single_values`], [Acceleration, temperature; the sensor is off afterwards],
  [`changes_the_range`], [1 g in all four ranges; refusal while streaming],
  [`streams_without_gaps`], [180 000 samples in order, none from the turn-on time],
  [`time_stamps_are_exact`], [Calibrated and uncalibrated sensor against the true time],
  [`an_overrun_is_counted_and_visible`], [Stall of 40 ms during a transfer],
  [`failed_transfers_do_not_stop_the_stream`], [One and twenty failed transfers],
  [`damaged_data_is_never_delivered`], [Ten bursts with a damaged word],
  [`a_loose_wire_does_not_block_the_system`], [Data line stuck at 0 and at 1; no storm of interrupts],
  [`a_sensor_that_lost_its_supply_can_be_started_again`], [Silence, then new start with the same range],
  [`a_failed_start_leaves_the_buffer_off`], [Missing sensor, failed transfers],
  [`another_chip_is_refused`], [Wrong identification],
  [`delivers_a_single_axis`], [Selection of channels],
  [`the_watermark_follows_the_buffer`], [Smallest, middle and largest watermark],
  [`survives_parallel_use_and_unbinding`], [Two threads read while the driver is unbound 15 times],
  [`a_removed_sensor_ends_the_reader`], [`ENODEV` for a waiting program],
  [`can_be_unloaded_and_loaded`], [Five times during a stream],
  [`the_service_works_on_the_driver`], [Velocity, alarm, loss of the supply, recovery, clean end],
  [`a_recording_can_be_evaluated`], [Data of the device in a file, evaluated later by the service],
  caption: [Driver tests, 19 of 19 passed])

== System test

`linux/tests/system/run.sh` starts an installed system with the original kernel of Raspberry Pi OS. Only the sensor is replaced by the model, which `linux/tests/model/model.sh` connects while the system is running. The check passes in 20 of 20 points:

- Without a sensor the service runs and reports `no_data`.
- When the sensor appears, the driver is loaded by itself, and the broker receives the new state.
- The samples arrive: about 537 000 samples in 20 s without an overrun. The virtual machine runs in real time, so a busy PC can cause overruns; they are counted correctly.
- A sound machine is in zone A. Strong vibration raises an alarm with the right severity (10.77 mm/s).
- Impacts at the rate of the outer race raise an alarm for this part only, while the severity stays in zone A.
- A loss of the supply is reported, and the sensor is started again.
- The service is restarted after a crash and measures again.
- Nothing was denied to the service, and the sensor was used correctly.
- After the sensor has been removed, the service reports `no_data` and keeps running.

The same script runs the model on the board. `model.sh report` measures the sampling rate, the overruns and the processor time of driver and service there, also under load, before a sensor is available. With the model, the time of the driver contains the calculation of the signal instead of the transfer on the bus.

== Tests of the service

#tbl((80mm, 1fr), ([Test], [Checks]),
  [`fourier_transform`], [Comparison with the definition; inverse],
  [`velocity_of_a_sine`], [Six frequencies within 1 %; peak at 159.155 Hz],
  [`severity_ignores_other_frequencies`], [3 Hz, 1100 Hz, constant acceleration],
  [`bearing_frequencies`], [Factors of the 6205 bearing],
  [`finds_the_damaged_part`], [Outer race, inner race, ball in noise],
  [`sound_bearing_gives_no_line`], [400 evaluations below 5],
  [`alarm_needs_confirmation_and_hysteresis`], [Single impacts, value near a limit, rise and fall],
  [`test_good_machine`, `test_unbalance`], [Zone A without events; one event to zone D],
  [`test_damaged_bearing`], [One alarm for the outer race, zone stays A],
  [`test_gap_discards_the_window`], [Evaluation starts again after a gap],
  [`test_wrong_configuration_is_explained`], [Eleven kinds of errors],
  [`test_waits_for_a_missing_sensor`], [Status, clean end],
  [`test_shipped_configuration_is_valid`], [Example file],
  [`test_messages_survive_a_late_broker`], [Late start and restart of the broker, last will],
  caption: [Service tests, 15 of 15 passed])

With the nine scenarios of the clock, 10 checks of the overlay, 19 driver tests, 20 system checks and 15 service tests, 73 checks run automatically. The driver is checked with `checkpatch.pl --strict` and `sparse` without remarks.

== Errors found during development

The table lists errors that the tests and reviews found, because they show what a change to these parts has to observe.

#tbl((1fr, 1fr), ([Error], [Correction]),
  [A stall between fill level and data caused a gap that nobody noticed.], [Fill level is read again after the data, DD-07.],
  [A data line stuck at 1 looked like an overrun and was read again without a pause.], [The fill level is checked for sense first.],
  [After an overrun the driver learned the rate of the sensor again.], [The learned period is kept.],
  [If the service started before the module `industrialio` was loaded, systemd refused the sensor to it until the next restart.], [The unit loads the module first, DD-22.],
  [The SPI clock could rise to 25 MHz with the core clock.], [Fixed core clock, DD-10.],
  [A damaged outer race also caused warnings for other parts.], [Median of the harmonics, DD-16.],
  [If the broker started after the service, no connection was ever made.], [The service repeats the first attempt.],
  caption: [Errors found and corrected])

#block(breakable: false)[
== Commissioning checks <commissioning-checks>

These checks are carried out on the board and on the machine.

#tbl((10mm, 1fr, 1fr), ([No.], [Check], [Criterion]),
  [1], [Install the packages and restart], [`cat /sys/bus/iio/devices/iio:device0/name` shows `iis3dwb`],
  [2], [`vcgencmd measure_clock core`; SPI0 with an oscilloscope], [500 MHz; mode 3, clock 10 MHz, clean edges],
  [3], [Single value with the sensor lying flat], [1 g ± 5 % on the vertical axis],
  [4], [Stream for 24 hours], [`overruns` and `errors` stay at 0],
  [5], [Stream for 1 hour under load, `stress-ng --cpu 4 --io 2`], [`overruns` stays at 0],
  [6], [Vibration calibrator, 159.2 Hz], [Velocity within the tolerance of sensor and calibrator],
  [7], [Interrupt the supply of the sensor for a moment], [`no_data`, then `running` again],
  [8], [Machines with sound and damaged bearings], [Band and limits confirmed or adjusted],
  caption: [Commissioning checks])
]

= Limits, revisions and legal information

== Limits and extensions

- The shaft speed is a fixed setting. Machines with variable speed need a speed signal, because the rates of the bearing defects follow the speed.
- The service evaluates one sensor. The driver supports several; a second one needs its own chip select and interrupt pin.
- The severity starts at 10 Hz. Slow machines need a lower limit and a longer window.
- Results are not stored on the device beyond the system log. Trends are the task of the system that receives the messages.
- The system supports maintenance. It has no safety function and does not replace the protective devices of the machine.

== Revision history

#tbl((18mm, 32mm, 1fr), ([Revision], [Date], [Changes]),
  [1], [29 December 2026], [First version, for product version 1.0],
  caption: [Revision history])

== Legal information

#legal
