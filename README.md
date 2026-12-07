# STM32 Telemetry Node

Bare-metal C firmware for an STM32 Nucleo-F411RE. It reads an MPU-6050 IMU and a BMP280 barometer over I2C and streams binary telemetry frames to a host over UART. No vendor HAL, no CMSIS, no RTOS: the firmware is written by hand, from the startup code up.

Phase 1, the telemetry node, shipped on 1 Dec 2026. Phase 2 puts the data in a browser and lives in the [host repo](https://github.com/maksim-pokhiliy/stm32-telemetry-host). Phase 3 puts a TF-Luna rangefinder on a servo, sweeps the room and draws a live map in that dashboard.

```mermaid
flowchart LR
    IMU["MPU-6050<br/>IMU"]
    BARO["BMP280<br/>barometer"]
    LUNA["TF-Luna<br/>rangefinder"]
    MCU["Nucleo-F411RE<br/>bare-metal C"]
    SERVO["MG90S<br/>pan servo"]
    PC["host PC"]
    WEB["browser<br/>dashboard, M8"]

    IMU -->|I2C| MCU
    BARO -->|I2C| MCU
    LUNA -.->|M10| MCU
    MCU -.->|"PWM, M9"| SERVO
    MCU -->|"UART frames"| PC
    PC -.->|"bridge to MQTT, M7"| WEB
```

Solid lines work today. Dashed lines are on the [roadmap](#roadmap).

## Highlights

- **Hand-written bare-metal C with no vendor HAL and no CMSIS.** The firmware brings its own startup code, vector table, linker script and register definitions ([D-006](docs/DECISIONS.md), [D-007](docs/DECISIONS.md)). How AI was and was not used: [How this repo is written](#how-this-repo-is-written).
- **Drivers that do not hang.** Polled UART and I2C drivers at register level, with every wait bounded by the SysTick counter ([D-008](docs/DECISIONS.md)). A sensor that holds SDA low is clocked free, and both sensors come back on their own after the SDA wire is pulled and put back ([D-013](docs/DECISIONS.md)).
- **Sensor arithmetic checked digit for digit.** The BMP280 driver compensates in integers by the datasheet formulas, and at the acceptance 1001 consecutive samples matched an independent implementation.
- **A protocol specified before the code.** COBS framing, a CRC-16, three frame types and a version byte, in [docs/TELEMETRY.md](docs/TELEMETRY.md). The bench captures in the [host repo](https://github.com/maksim-pokhiliy/stm32-telemetry-host) are the fixtures its parser will be built on.
- **Tested on the target.** One image has a self-test boot mode that prints 67 verdicts, and this README says [what was not verified](#bench-results). The image is 23300 bytes.

## Status

Phase 1 is complete: M1 to M6, each verified on the bench, the last on 1 Dec 2026. The project started in Sep 2026, and the hardware arrived on 5 Oct 2026.

Phase 2, the bridge and the dashboard, starts in the [host repo](https://github.com/maksim-pokhiliy/stm32-telemetry-host). M9 of phase 3 starts here at the same time. AI writes the host code and I only review it, so the hand-written C goes on meanwhile. Otherwise phase N+1 is still discussed after phase N ships. Harvard CS50x is paused while this project is in development.

## How it works

The board has no network interface and the firmware gets no network stack: its link to the world is the UART. The PC is the gateway. In phase 2 it runs the bridge that publishes the frames to a managed MQTT broker, and the browser subscribes over WebSockets. The public dashboard replays a recorded session while the board is off and switches to live when it is on ([D-005](docs/DECISIONS.md)).

### Firmware modules

| Module | What it does |
|---|---|
| `src/startup.c` | the reset handler, the default handler and the vector table |
| `src/stm32f411_regs.h` | register definitions written by hand, in place of CMSIS ([D-006](docs/DECISIONS.md)) |
| `src/systick.c` | the millisecond tick: a getter, an elapsed-time helper and a delay |
| `src/uart.c` | polled USART2 driver; every wait on the transmitter is limited to 2 ms |
| `src/i2c.c` | polled I2C1 master: write a register, read N bytes from a register, bus clear, recovery; every wait is limited to 5 ms |
| `src/mpu6050.c` | IMU driver: identity check, configuration, one 14-byte read into seven raw values |
| `src/conversions.c` | the temperature arithmetic of the MPU-6050 |
| `src/bmp280.c` | barometer driver: calibration, one 6-byte read, compensation to hundredths of a degree and to pascals in Q24.8 |
| `src/telemetry.c`, `src/crc16.c` | the SAMPLE, DIAG and CALIB frames, their COBS encoding and the CRC |
| `src/selftest.c` | the tests of the self-test boot mode |
| `src/app.c` | `main`: the periodic tasks of both boot modes, the statistics, the recovery of a failed sensor |
| `src/status.h` | the one status type every driver returns ([D-008](docs/DECISIONS.md)) |

The bus driver speaks registers. A sensor driver knows its register map and touches no STM32 register ([D-009](docs/DECISIONS.md)).

### Two boot modes

One image has two boot modes ([D-010](docs/DECISIONS.md)). The USER button on PC13 is read once after reset.

| | Button released: NORMAL | Button held: SELFTEST |
|---|---|---|
| Output | one line of text, then binary frames | text a person can read |
| Before the sensors start | nothing | 67 verdicts, PASS or FAIL: the CRC, the encoding of the three frames, the conversions of both sensors, a bus scan and the bus self-test |
| First sample | about 261 ms after reset | about 1.26 s after reset |

## Telemetry protocol

The protocol was specified before the code ([D-012](docs/DECISIONS.md)). Version 1 is complete in [docs/TELEMETRY.md](docs/TELEMETRY.md): the byte layouts, the sensor status codes, the order of the receiver's checks and three reference frames.

| Frame | Sent | Carries |
|---|---|---|
| SAMPLE | about every 100 ms | the readings of both sensors, a status for each, a sequence number and the time of each read |
| DIAG | once a second | the counters of the last interval |
| CALIB | after each successful init of the barometer | the barometer's calibration words |

Every frame is COBS-encoded with a zero byte as delimiter. It carries a two-byte header of frame type and protocol version and a CRC-16/IBM-3740, and its multi-byte fields are little-endian. Nominally the stream is 508 bytes a second, 4.4% of what 115200 baud can take.

The format is the contract between this repo and the host repo: the specification lives here, and the captures recorded on the bench are its fixtures there.

## Fault handling

- **No wait is unbounded** ([D-008](docs/DECISIONS.md)). Every wait on the UART transmitter is limited to 2 ms and every wait in the I2C driver to 5 ms, both by the SysTick counter. With the SDA wire pulled, a bus scan ends in 112 timeouts instead of hanging.
- **A stuck bus is clocked free.** A reset of the MCU does not reset a sensor, and one that was sending a byte keeps SDA low. `i2c_init` then drives SCL for up to nine pulses until SDA goes high (UM10204 3.1.16).
- **Every read is checked** ([D-013](docs/DECISIONS.md)). Each driver reads back its sensor's configuration after every read. A sample that fails the check goes out with a status that says so and with its fields zeroed.
- **A failed sensor comes back on its own.** It is taken out of service and initialised again every 1000 ms until an init succeeds. A barometer reset by command and a bus disconnected and connected again both recover without a reset of the board.

## Bench results

| Check | Result |
|---|---|
| Self-test | 67 PASS and no FAIL |
| BMP280 compensation | 1001 consecutive samples equal, digit for digit, to an independent implementation of the datasheet formulas |
| Steady stream, M5 | over 100 s every report showed ten good samples from each sensor |
| SDA held low at reset | reproduced with the debugger, once per sensor: the next boot reported one bus clear and both sensors streamed |
| Accelerometer, six positions by hand | biases of about +27, +21 and -218 mg on X, Y and Z; sensitivities -0.23%, +0.54% and +3.45% against the nominal |
| Gyroscope, four turns of about 90 degrees | integrated to 85.8 degrees about Z, -95.3 and 91.7 about Y and 88.6 about X |
| Image | 23300 bytes: text 23296, data 4, bss 136 |

The Z offset of the accelerometer is beyond the typical ±80 mg of the Product Specification. Its cause is not established, and nothing is corrected.

Not verified:

- the alignment, the stillness and the true angles of the sensor checks, which had no fixture and no reference;
- the sensor offsets over temperature, time and power cycles;
- the filter coefficient of the BMP280 by a step response;
- the absolute pressure against a reference instrument;
- a reset of the MPU-6050 or a power loss of either sensor on a running stream;
- the spare MPU-6050;
- the SCL frequency, and the millisecond tick against a reference clock.

The full record, milestone by milestone, is in [docs/MILESTONES.md](docs/MILESTONES.md).

## Hardware

- STM32 Nucleo-F411RE
- MPU-6050 IMU and BMP280 barometer on one I2C bus, both powered from the 3V3 pin
- TF-Luna rangefinder on an MG90S pan servo (phase 3)
- breadboard, jumper wires, a separate 5 V supply for the servo

| Signal | Pin | Notes |
|---|---|---|
| USART2 TX, RX | PA2, PA3 | the ST-LINK virtual COM port, 115200 baud, 8N1, no flow control |
| I2C1 SCL, SDA | PB8, PB9 (Arduino D15, D14) | standard mode at a nominal 100 kHz; the only pull-ups are the ones on the two breakouts |
| MPU-6050 | address 0x68 | |
| BMP280 | address 0x76 | |
| USER button | PC13 | selects the boot mode at reset |
| LD2 | PA5 | the LED of M1 |

Bill of materials, bench tools, wiring and measurements: [docs/HARDWARE.md](docs/HARDWARE.md).

## Build, flash, debug

Toolchain: arm-none-eabi-gcc 13.2.1, GNU Make 4.3, gdb-multiarch 15.1 and stlink 1.8.0 on Ubuntu 24.04 inside WSL2. The board is plugged into Windows and forwarded into WSL with usbipd-win; the forward is repeated after every replug. The sources compile without warnings under `-Wall -Wextra -Wconversion -Wshadow`. Source layout, build flags and the initial stack pointer: [D-007](docs/DECISIONS.md).

| Command | What it does |
|---|---|
| `make` | builds `build/firmware.elf`, `build/firmware.bin` and a map file and prints the section sizes |
| `make flash` | writes the binary at 0x08000000 with st-flash |
| `make clean` | removes `build/` |

Serial console, on `/dev/ttyACM0` in WSL:

```sh
picocom -b 115200 /dev/ttyACM0
```

In the NORMAL mode the frames look like noise in a terminal. Hold the USER button at reset to get the text of the SELFTEST mode.

Debugging takes two terminals. `st-util` runs in the first, and in the second:

```
$ gdb-multiarch build/firmware.elf
(gdb) target extended-remote localhost:4242
```

## Roadmap

Phase 1, telemetry node (this repo):

- [x] M0: repo, plan, hardware ordered (Sep 2026)
- [x] M1: toolchain bring-up + LED blink (24 Oct 2026)
- [x] M2: UART "hello" to host (28 Oct 2026)
- [x] M3: I2C bus scan, sensors detected (16 Nov 2026)
- [x] M4: MPU-6050 readout (23 Nov 2026)
- [x] M5: BMP280 readout (27 Nov 2026)
- [x] M6: framed telemetry stream to host (1 Dec 2026)

Phase 2, host side, in [stm32-telemetry-host](https://github.com/maksim-pokhiliy/stm32-telemetry-host):

- [ ] M7: frame parser and serial-to-MQTT bridge, built on dumps recorded at M6
- [ ] M8: live plots in the browser, replay of a recorded session when the board is off

Phase 3, scanning rangefinder (firmware here, map in the phase 2 dashboard):

- [ ] M9: servo sweep (timers, PWM)
- [ ] M10: TF-Luna readout
- [ ] M11: live map of the room in the dashboard

Scope: bare-metal C, I2C, UART, timers/PWM. Out of scope: RTOS, SPI, flight control, networking on the board, a mobile platform. The scanner stays on a static mount: no odometry, no SLAM, reasons in [D-002](docs/DECISIONS.md). The rangefinder interface, UART or I2C, is decided at M10 and goes into the same decision log.

## Why

Seven-plus years as a software engineer on web products, including real-time device control over MQTT, none of it on the firmware side. I am moving into embedded, and this repository is where that happens in public: one microcontroller, two sensors, one serial link, written from scratch while I learn C and the STM32 platform. An IMU and a barometer are the sensor pair flight controllers start from; phase 1 stops at reading them and streaming the data. Phase 2 puts that data in a browser, which is the stack I already know. Phase 3 adds a scanning rangefinder, because a map drawing itself in a browser is a better demo than a column of numbers.

## How this repo is written

All firmware code in this repo is hand-written as part of the learning process (this repo doubles as my C learning log); AI is used for study and review, not code generation. The words around the code are a different case: AI writes the documentation and the commit messages from my decisions and the bench records.

Two footnotes:

- Recorded in the M2 commit: after the first UART evening I let an AI rename identifiers and trim comments in two files that already worked, `src/startup.c` and `src/stm32f411_regs.h`; every register value and every line of logic is mine.
- On dates: the sixteen firmware commits of M5 carry the day the milestone was accepted, 27 Nov 2026, because they were cut that day from the editor's saved versions of 24 to 26 Nov, each at a state that builds without warnings; every commit body names the moment its tree was saved.

The [host repo](https://github.com/maksim-pokhiliy/stm32-telemetry-host) is a different case, as [D-004](docs/DECISIONS.md) allows. It is web code, the stack I already work in, so there AI writes the code and I review every change.

## Documentation

| Document | What is in it |
|---|---|
| [docs/MILESTONES.md](docs/MILESTONES.md) | milestone by milestone: what was set up, the bench numbers and what was not verified |
| [docs/DECISIONS.md](docs/DECISIONS.md) | the decision log, D-001 to D-013: the context, the options and the reasons |
| [docs/TELEMETRY.md](docs/TELEMETRY.md) | the specification of protocol version 1 |
| [docs/HARDWARE.md](docs/HARDWARE.md) | parts, bench tools, wiring and measurements |

## License

MIT
