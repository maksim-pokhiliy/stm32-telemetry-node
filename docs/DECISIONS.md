# Decisions

Decision log for choices that are expensive to reverse: telemetry frame format, driver layout, build setup, host-side tooling, sensor and scope choices. One entry per decision, appended in order, never rewritten; a changed mind gets a new entry that supersedes the old one.

## Template

### D-NNN: Short title

- Date: YYYY-MM-DD
- Status: accepted (or: proposed, superseded by D-NNN)

**Context.** The situation that forced a choice, the constraints, the alternatives considered.

**Decision.** What was chosen and why.

**Consequences.** What gets easier, what gets harder, what to watch for.

## Log

### D-001: Phase 2 is a scanning rangefinder with a live map

- Date: 2026-09-29
- Status: accepted; the milestone numbering is superseded by D-003, the sensor choice and the scope stand

**Context.** The telemetry node (M0-M6) reads an IMU and a barometer and streams frames to a serial terminal. Correct, and dull to watch. The project needs a demo that carries a README gif and a short video on its own, and the host side should use the stack the author already knows, the web. A room scanner does that, and its first five links (toolchain, UART, bus, sensor readout, framed stream) are the M1-M6 roadmap verbatim; only the payload and the consumer change. Sensor candidates: HC-SR04 ultrasonic (cheap, wide cone that smears walls and corners into a submarine-movie radar), VL53L1X laser time-of-flight (I2C, room-scale range, an honest but soft outline), TF-Luna (single-beam rangefinder, the longest range and the narrowest beam of the three, UART or I2C).

**Decision.** Phase 2, milestones M7-M9: a TF-Luna on an MG90S pan servo sweeps the room, the firmware streams angle-distance pairs to the host as telemetry frames, the host draws a live map in a web dashboard. TF-Luna over the cheaper options because the map is the product and the beam width decides how it looks. MG90S over SG90 for the metal gears: less backlash, repeatable angles, a map that does not breathe. Phase 1 milestones and dates do not move; phase 2 starts after M6 ships. The rangefinder interface (UART or I2C) is decided at M8 and gets its own entry.

**Consequences.** New ground: timers and PWM for the servo, possibly a second serial link, and a separate 5 V rail so the servo does not brown out the Nucleo over USB. Hardware for both phases is ordered together (docs/HARDWARE.md). The wording stays "scanning rangefinder + live map": no "SLAM", no "lidar cartography", because there is no odometry and no pose stitching, and any embedded interviewer sees that gap in a second.

### D-002: No mobile platform

- Date: 2026-09-29
- Status: accepted

**Context.** With a rangefinder in hand the next idea is obvious: put it on a wheeled chassis and scan the whole flat. The chassis is a weekend: a kit, two motors, a driver board. The mapping is not. To place a measurement on the map the firmware needs the platform's pose at the moment of the measurement, and a cheap chassis has no way to know it. Wheel odometry drifts from the first metre (slip, wheel diameter tolerance, and no encoders on TT motors at all), a gyro heading drifts within minutes, and correcting either from a single-beam rangefinder is SLAM: a richer sensor, a graduate-level class of math, and a compute budget that in hobby terms means ROS on a Linux board, not bare-metal C on an F411. It would also break the story of this repo. The demo argument points the same way: a static scan gives a sharp room outline, a naively moving one gives doubled walls and a drift spiral. Three times the effort for a worse video.

**Decision.** No wheels in this project. The scanner stays on a static mount. If a phase 3 ever happens it is stop-and-scan: drive, stop, take a full static scan, send it as one frame, drive on. Every scan stays clean, SLAM is sidestepped, and the new skill is real: encoders and PID to drive straight and turn an honest 90 degrees. Rule for the project from here on: phase N+1 is discussed after phase N ships. Phase 3 is not discussed before M9 is done.

**Consequences.** Scope stays bare-metal C with I2C, UART and timers/PWM. The README avoids "SLAM", "mapping robot" and "lidar cartography". The vocabulary (odometry drift, dead reckoning, loop closure) is worth knowing anyway: "I understand why I did not do SLAM on an MCU with a single-beam rangefinder" is a better interview answer than a crooked robot on GitHub.

### D-003: Host side before the scanner

- Date: 2026-09-30
- Status: accepted; supersedes the milestone numbering of D-001

**Context.** D-001 put the scanner right after the telemetry node and left the host side for the last milestone. That leaves M6, the framed stream, validated only by a serial terminal, which shows bytes but checks neither framing nor checksums. It also builds the host pipeline and the scanner in one step, a big-bang integration at the very end. The host side is the author's native stack and the fastest part to build, and it is also the most comfortable place to overbuild.

**Decision.** Phase 2 is the host side: M7 a frame parser and a serial-to-MQTT bridge, built and tested on dumps recorded at M6; M8 live plots in the browser, with replay of a recorded session when the board is off. The scanner becomes phase 3: M9 servo sweep, M10 TF-Luna readout, M11 the live map in the same dashboard. Phase 1 milestones and dates do not move. Phases are defined by a shipped outcome, not by an activity: phase 1 ends when the board streams framed telemetry, not when the soldering ends. Phase 2 is time-boxed to the bridge, the plots and the replay: no auth, no database, no servers of the author's own.

**Consequences.** The protocol gets a real consumer while it is still warm, so framing and checksum mistakes surface before the scanner depends on it. When the scanner arrives, only the payload and one visualization are new. The full story, device to protocol to bridge to browser, exists after phase 2 even if phase 3 slips. The rule of D-002 ("stop-and-scan" is the earliest candidate for a phase 4) still applies, and its "M9" now reads M11.

### D-004: Firmware and host side live in separate repos

- Date: 2026-09-30
- Status: accepted

**Context.** The host side is a bridge process and a web dashboard sharing a frame parser. Options: a monorepo with the firmware, a GitHub organisation with one repo per tier, or two repos. This repo's premise is hand-written firmware; the host side is web code, where a different authoring policy is fine.

**Decision.** Two repos. This one stays pure C: firmware, decision log, hardware notes, and the demo gif with a link to the host repo. The host repo holds the bridge and the dashboard together, because they share the parser and the frame types, and nobody wants to publish a package for a parser of a couple of hundred lines. No organisation: that is a tool for a team or a brand, and a reader opens a repo, not an org page. The frame format is the contract between the two repos: the spec lives here in the decision log, and raw dumps recorded from the board are the fixtures the host parser tests against.

**Consequences.** Two toolchains, two CI setups and two READMEs stay apart, and the "hand-written" disclaimer of this repo stays absolute. The AI policy for the host repo is decided there. A protocol change is a two-repo change, which is the point: it forces the spec to be written down first.

### D-005: Host transport is a managed MQTT broker, replay first

- Date: 2026-09-30
- Status: accepted

**Context.** The demo should be viewable by someone in another city, and "switch the board on and it streams" is the goal. The board has no network interface, so the firmware cannot talk to a broker; the PC it is plugged into can. That is the standard node-gateway topology: a node on bare metal over UART, a gateway with the network stack, a broker, a browser. Candidates for the relay: a managed MQTT broker with WebSocket support, a self-written WebSocket relay on a rented server, a tunnel exposing the local bridge, or a realtime database. Live only works while the board and the PC are on, and a visitor opens the link when they are off.

**Decision.** The bridge on the PC publishes frames to a managed MQTT broker with a free tier; the dashboard subscribes with MQTT over WebSockets. One code path serves the desk and the remote viewer. The "API" is the topic layout and the payload schema, not REST routes. Publishing credentials live only in the bridge, the browser uses a read-only user, and a retained message carries the last frame. The dashboard is replay first: a recorded session ships with the static site and plays by default, labelled with its recording date; the view switches to live, labelled as such, when a stream is up. No database: browsing history is a later phase or never. No network on the board: a WiFi module and a TCP/IP stack in the firmware would be a phase of its own. The gateway can later become a small Linux board, so that "switch it on and it streams" is literal, with no firmware change.

**Consequences.** One hosted dependency, the broker, and its credentials to manage. Recorded dumps do quadruple duty: parser fixtures, offline development without the board, the public demo, and the replay mode. Firmware scope is untouched; the mistake to avoid is putting the MQTT client on the node.

### D-006: Hand-written peripheral register definitions

- Date: 2026-10-19
- Status: accepted

**Context.** Bare-metal firmware requires direct access to STM32 peripheral registers. Two approaches were considered: using CMSIS device headers from Arm/ST or defining the required register addresses and bit masks manually from RM0383. The repository is both a working firmware project and a public C learning log, where understanding the hardware and writing firmware independently take priority over development speed.

**Decision.** Use hand-written register definitions for Phase 1 (M1-M6), without CMSIS device headers or HAL. Define only the registers and bit masks actually needed by the firmware in `src/stm32f411_regs.h`, using names consistent with RM0383. Register addresses use the `_ADDR` suffix to distinguish them from register values. AI may assist with documentation lookup and explanations, but the author writes the definitions and verifies them against the reference manual and hardware.

**Consequences.** Every register address, bit position and mask must be understood and explicitly defined, improving familiarity with the STM32 memory map and peripheral architecture. The firmware remains fully hand-written without external device-header dependencies. The trade-offs are additional manual work, repetitive definitions and the risk of transcription errors. Register definitions must be checked against RM0383 and validated through debugging or hardware tests as peripherals are introduced. CMSIS remains a possible alternative for future phases if the maintenance cost outweighs the educational benefit.

### D-007: Source layout, build and the initial stack pointer

- Date: 2026-10-24
- Status: accepted

**Context.** M1 produced the first files that had to live somewhere: a linker script, startup code, a register header and a build. The layout was chosen on 8 Oct 2026 and is written up here at the close of M1. The alternatives were a vendor-style tree (CMSIS folders, a generated project, a `Startup/` directory with an assembly file) and a flat layout the author understands completely. The initial stack pointer needed a home too: the factory demo firmware on the board reports an initial SP of 0x20000560, a fixed-size stack placed right after its data, while the ST linker templates put the stack at the top of RAM.

**Decision.** Flat layout: the linker script `stm32f411re.ld` at the repo root, all C in `src/`, one module per `.c` and `.h` pair, the register header `src/stm32f411_regs.h` (D-006), a GNU `Makefile` at the root once the hand-typed commands stopped changing, build products in `build/`, which is gitignored. The build is `arm-none-eabi-gcc -mcpu=cortex-m4 -mthumb -Og -g3 -ffreestanding -Wall -Wextra` with `-MMD -MP` dependency files, linked through the gcc driver with `-nostdlib -lgcc -T stm32f411re.ld` and a map file, `objcopy -O binary` for the flash image, `st-flash write` at 0x08000000. The initial stack pointer is the top of SRAM, `ORIGIN(SRAM) + LENGTH(SRAM)` = 0x20020000, defined once in the linker script as `STACK_TOP` and referenced from C as an address: the stack grows towards lower addresses, so placed at the top it gets all of SRAM below it.

**Consequences.** Everything the chip executes is in files the author wrote, and `size`, `objdump` and `nm` on `build/firmware.elf` are the ground truth for what landed where. No startup assembly: the reset handler is C, with the vector table as a C array in its own section. The flat `src/` will need structure when drivers multiply; that is a later entry. `-nostdlib` means no libc and no C runtime: `-lgcc` is on the link line for the day a 64-bit division or a float needs a helper, and anything else (memcpy, printf) is written here or not used. The stack has no guard: it grows down towards `.bss` without warning, so stack depth is something to watch once interrupts and drivers arrive. The FPU stays off (`-mfloat-abi=soft` by default) until a decision at M5, when floats first appear.

### D-008: Drivers return one status type and bound every wait

- Date: 2026-11-16
- Status: accepted; the list of status values and the note that a timeout also covers bus errors are superseded by D-009, the rule stands; D-013 adds `DRIVER_INVALID_DATA` at the end of the list

**Context.** I2C in M3 is the first peripheral here whose operations can fail because of the hardware: an address nobody answers, a wire that is off, a bus that is held low. The UART module from M2 cannot report a failure at all. Whatever shape the first failing function took, the sensor drivers of M4 and M5, the stream of M6 and the phase 3 drivers would inherit it, so the shape was chosen during M3 and is written up here at the close of the milestone. Three were considered: (A) one status enumeration for the whole project, returned by every driver function, with data going out through pointer parameters; (B) a `bool` result plus a global "last error" variable; (C) one integer in the Linux kernel style, zero for success, negative for an error, positive for a byte count.

**Decision.** A. `src/status.h` defines `status_t` with `DRIVER_OK`, `DRIVER_NO_ACK` and `DRIVER_TIMEOUT`. A driver function returns it directly, and future read functions hand their data back through output parameters. Success is `DRIVER_OK` rather than an I2C word such as "ack", because the type is shared by all drivers. The enumeration grows when a driver has a result that a caller will act on, not before. Time comes from the SysTick millisecond counter of M2; each module names its own limit as a constant, 5 ms per wait in the I2C driver. No new driver waits on a hardware state without a limit. An operation that failed reports its own failure even when the recovery of the peripheral that follows succeeds. B was rejected because the stored error can be overwritten by another operation before anyone reads it. C was rejected because it mixes a status, a byte count and, later, unsigned register data in one value.

**Consequences.** Every call site has to look at the result, and the M6 stream can report a silent sensor in a frame and keep running where an unbounded wait would hang it. The bound is only as good as the tick: a driver called before SysTick runs, or with interrupts masked, waits forever again, so a running tick is a precondition of every driver call. A limit of N ticks expires between N-1 and N milliseconds, because the start is sampled somewhere inside a tick: the 5 ms I2C limit is 4 to 5 ms against an address frame of about 0.1 ms at 100 kHz, and a limit of 1 could expire at once. A failed I2C wait costs its 5 ms plus the bounded waits of the recovery, which is what the main loop pays per dead device. `DRIVER_TIMEOUT` is an umbrella for now: an arbitration loss ends as a timeout and the bus error flag is not read; a separate value is added when a caller needs the difference. The UART module predates the rule and still waits on TXE and TC without a limit; that is revisited with the M6 stream. The enumeration is one byte in this build (short enums are the bare-metal ARM ABI default, `Tag_ABI_enum_size: small` in the ELF attributes), so it is an in-memory type: the frame format of M6 defines its own encoding for a status.

### D-009: The bus driver speaks registers, each sensor gets its own driver

- Date: 2026-11-23
- Status: accepted; refined by D-011, which moves the compensation of the BMP280 into its driver; refined by D-013, which checks the sensor configuration on every measurement read; the recovery has clocked a stuck SDA free since M5, so the sentence on UM10204 3.1.16 below describes M4; the MPU-6050 driver has written its measurement ranges since M5, so the last sentence below describes M4 as well

**Context.** M4 reads the first sensor, and the BMP280 of M5 hangs on the same bus. Both chips are a table of 8-bit registers. A write is the device address, a register address and a data byte. A read is the device address, the register address, a repeated START, the device address again and then the data bytes, with a NACK from the controller on the last one. On the STM32F4 the end of a receive is three different sequences, for one byte, for two and for more than two (RM0383 18.3.3), and a wrong one leaves the bus held. The question was where that knowledge lives and what a sensor driver calls. Three shapes were considered: (A) the bus driver exposes register operations, write one register and read N bytes starting at a register, and builds each transaction itself; (B) the bus driver exposes raw transfers, write bytes with or without a STOP and read bytes, and every sensor driver assembles its own transactions; (C) the sensor driver works on the I2C1 registers directly. Two smaller questions rode along: whether sensor drivers get a status type of their own, and whether a sensor driver returns raw counts or physical units. The choice was made in the first session of M4, before the first register function, and is written up here at the close of the milestone.

**Decision.** A. `src/i2c.h` grows `i2c_write_reg(dev_addr, reg_addr, value)` and `i2c_read_reg(dev_addr, reg_addr, buf, len)`. The device address is the unshifted 7-bit address, the register address is one byte, and a read takes any length from one byte up and picks the receive ending itself. The repeated START, the flags, the three endings, the STOP and the recovery stay in `src/i2c.c`. `src/mpu6050.c` knows the register map and the data format of the sensor, calls the two bus functions and touches no STM32 register. It includes `i2c.h` directly: there is no replaceable transport underneath, and none is claimed. The sensor driver returns raw counts: `mpu6050_read_sample` fills a struct of seven `int16_t`, three accelerometer axes, the temperature and three gyroscope axes in register order. Scaling, calibration and filtering are not the driver's job, and the temperature conversion sits in the application. A sample is handed over whole or not at all: the 14 bytes go into a local buffer and the caller's struct is written only after a successful read. The status type stays the one of D-008 and grows the way D-008 said it would, by results a caller acts on: `DRIVER_NO_ACK` becomes `DRIVER_NO_ACK_ADDR` and `DRIVER_NO_ACK_DATA`; `DRIVER_INVALID_ARG` answers an address above 0x7F, a null buffer or a zero length before the bus is touched; `DRIVER_WRONG_ID` means the identity register did not hold the expected value; `DRIVER_BUS_ERROR` reports the bus error and arbitration lost flags, which D-008 had left under the timeout. B was rejected because every sensor driver would repeat the fragile part, the STOP and the receive ending. C was rejected because it mixes the two layers. A separate status type for sensor drivers was discussed and dropped: one type keeps every call site the same.

**Consequences.** The BMP280 driver of M5 needs no new bus code. The interface fits devices with this register model and nothing else: a device with 16-bit register addresses, or a transfer with no register pointer, needs a new bus function. When a read fails after it has started, the caller's buffer may be partly written, so a caller that must not publish half a result reads into a buffer of its own, as the MPU-6050 driver does; that guarantee covers sequential code, not a reader in an interrupt. The numeric values of `status_t` moved with the new members (a timeout was 2 and is 3), so a number in an old log is read against the enumeration of its day, and the M6 frame defines its own encoding, as D-008 already says. The recovery is still a reset of I2C1 inside the MCU: it does not clock free a target that holds SDA low (UM10204 3.1.16), and it does not put a sensor that lost its power back into its configuration. The sensor driver relies on the measurement ranges the chip has after its own power-on and does not write them; a reset of the board alone does not reset the sensor.

### D-010: Module boundaries, two boot modes in one image, one time API

- Date: 2026-11-27
- Status: accepted; the reason for the button over a build parameter is given in the context of D-012; since 4edcdc5 of M6 `systick_delay_ms` returns at once for `UINT32_MAX` as it does for zero, so no argument makes it wait forever, and `src/systick.h` states the delay contract and declares `SysTick_Handler`, which `src/startup.c` takes from it, so the sentences below on `UINT32_MAX` and on where the handler is declared describe M5

**Context.** By the end of M4 `src/startup.c` was 1189 lines: the reset handler and the vector table, the SysTick handler and its set-up, the temperature conversion, the bus scan, the 712-line bus self-test, the stream, the report and `main`, plus four experiments nothing called. The self-test ran on every boot after the sensor driver had configured the MPU-6050, took about 0.8 s and wrote the sensor's power register 204 times. The tick was a global that any module could write, and two modules each had their own delay loop. M5 adds a second sensor, so the file was split first, on 24 and 25 Nov 2026, and the choices are written up here at the close of the milestone. For the bench tests two shapes were on the table: (A) a build parameter, so that the default image carries no tests, which the reviewer had suggested; (B) one image that always carries the tests and chooses at boot whether to run them.

**Decision.** The modules: `src/startup.c` keeps the reset handler with the `.data` and `.bss` set-up, the default handler, the vector table and the call of `main`. `src/systick.c` owns the millisecond counter as a private `volatile uint32_t`, together with `SysTick_Handler`, `systick_init`, `systick_get_ms`, `systick_elapsed_ms` and `systick_delay_ms`. `src/app.c` holds `main`, the periodic tasks, the output and the statistics. `src/selftest.c` holds the diagnostics and the bench tests. `src/conversions.c` holds the arithmetic of the MPU-6050 temperature conversion and touches no hardware. The UART module, the I2C driver and the sensor drivers stay separate modules. For the tests, B: one image with two boot modes. NORMAL is the default. SELFTEST is selected by holding the USER button (PC13, low when pressed) during reset, and the button is read once. After the tests both sensors go through their normal init, and the tests are not run when `i2c_init` failed. Time has one API: a caller reads the counter only through `systick_get_ms`, measures with `systick_elapsed_ms(now, start)` and waits with `systick_delay_ms(n)`, which for a positive n returns once more than n ticks have passed, so that the phase of the tick cannot shorten the delay. Zero returns at once, and `UINT32_MAX` is not a valid duration. The delay needs a running SysTick and enabled interrupts.

**Consequences.** The image that passed the tests is the image that runs, and the tests no longer touch a sensor after its driver has configured it. The default boot reaches the first sample 219 ms after reset; the self-test mode takes about 1.09 s. The price is flash: `i2c_selftest` is 4284 of the 13848 bytes of the M5 image whether it runs or not. The button means something only at reset, and later presses are ignored. No module can write the tick any more. The two conventions for time differ and are easy to mix up: a timeout of N in the I2C driver expires between N-1 and N ms (D-008), a delay of N lasts between N and N+1 ms. `systick_delay_ms(UINT32_MAX)` would never return, which makes it the one wait whose bound depends on the caller keeping the contract; D-008 forbids unbounded waits, so no caller may compute a duration that can reach that value. `SysTick_Handler` is defined in `systick.c` and referenced by the vector table in `startup.c`, which declares it for itself. `src/app.c` is where the M6 framing lands, and the text lines it prints now are what the frame replaces.

### D-011: BMP280 configuration, and its compensation lives in its driver

- Date: 2026-11-27
- Status: accepted; refines D-009; refined by D-013, which keeps this configuration and decides validity, freshness and reinitialization; section 2 of D-013 supersedes the reading below of the repeats at the acceptance as coincidences: identical raw values do not establish whether the same conversion was read twice

**Context.** The BMP280 hands over two 20-bit raw values that mean nothing on their own: turning them into a temperature and a pressure takes twelve calibration words stored in the chip and the formulas of its datasheet (BST-BMP280-DS001 rev 1.26, 3.11.3), and the pressure formula needs an intermediate value of the temperature formula. D-009 had said that a sensor driver returns raw counts and that scaling and calibration are not its job, which was written with the MPU-6050 in mind. The sensor also had to be configured: forced or normal mode, the oversampling of each measurement, the filter and the standby time, for which the datasheet offers ready rows (Table 15), and the arithmetic had to be picked among the 64-bit integer formula, the 32-bit one (8.2) and the floating-point one (8.1). The author made the choices on 26 Nov 2026, and they are written up here at the close of M5.

**Decision.** The sensor is the one at address 0x76 with id 0x58. It runs in normal mode with the settings of the datasheet row "handheld device low-power": pressure oversampling ×16, temperature oversampling ×2, IIR filter coefficient 4, standby 62.5 ms, written as 0x28 to `config` and 0x57 to `ctrl_meas`. The nominal output rate is 10 Hz, and the application polls every 100 ms without synchronising to the sensor, so a poll may see the same measurement twice or skip one. `bmp280_init` resets the sensor by command, waits 2 ms and then polls `im_update` within a budget of 5 ms. The calibration is private to `src/bmp280.c`; a getter returns a pointer to const, and NULL until the init has succeeded. Raw counts are `uint32_t`. The temperature comes out as `int32_t` in hundredths of a degree Celsius by the 32-bit formula, the pressure as `uint32_t` in Q24.8, that is in 1/256 Pa, by the 64-bit formula. The compensation is pure arithmetic inside `src/bmp280.c`: it takes the calibration as a parameter and keeps `t_fine` local. `bmp280_compensate` computes the temperature and the pressure of one raw sample and writes the result only if both succeeded. This refines D-009: the calibration and the compensation that are specific to the BMP280 belong to its driver, and the raw counts stay available to the caller.

**Consequences.** The application gets physical units from the barometer and raw counts from the MPU-6050, whose one-line conversion stays outside its driver, so the two drivers no longer follow the same rule and D-009 is read together with this entry. A 64-bit division is not an instruction on this core: it pulls `__udivmoddi4` from libgcc, 700 bytes, and the pressure function itself is 506. No floating point entered the firmware, so the FPU question that D-007 left for M5 stays open. The formulas shift negative values to the right, which C leaves to the implementation; the driver pins the behaviour it needs with static assertions and writes the left shifts of values that can be negative as multiplications. With the calibration of this unit no raw value can overflow an intermediate; with arbitrary corrupted coefficients that is not guaranteed. The exact integer result for the datasheet example is 25767233, three counts below the 25767236 printed in the figure of 3.12, and the self-test expects the former. The polling is not synchronised, and the standby time of the sensor is specified only to ±25% (Table 2), so the stream cannot promise one fresh measurement per sample. An identical pair of raw values proves nothing either way: at the acceptance the filtered output repeated by coincidence about one time in eight. A sensor that was reset, or whose measurement is skipped, delivers 0x80000, which the compensation accepts as a valid input. What makes a sample valid, and how a frame says so, is decided with the M6 frame format.

### D-012: Binary telemetry framing and compatibility

- Date: 2026-11-27
- Status: accepted

**Context.** M6 replaces the normal-mode text stream with binary telemetry consumed by the host repository. The receiver must find message boundaries when attaching mid-stream or after a reset, check message integrity, distinguish measurement and service messages, and skip unsupported messages without losing the stream. Three framing approaches were considered: a marker with an explicit length, delimiter escaping such as SLIP, and COBS with a zero delimiter. The stream has to serve both boot modes of D-010. The reason for that choice is not stated in D-010 itself: the button gives one image for both modes, while a build parameter gives two different binaries.

**Decision.** Use COBS with a trailing zero byte as the frame delimiter.

Before COBS encoding, every message consists of a common header, the data of its type, and a two-byte CRC. The common header is exactly two bytes:

- byte 0: frame type, unsigned 8-bit;
- byte 1: protocol version, unsigned 8-bit.

The initial protocol version is 0x01. The initial frame types are:

- 0x01 SAMPLE: the results of one sensor polling round, nominally every 100 ms;
- 0x02 DIAG: diagnostic information, nominally once per second;
- 0x03 CALIB: BMP280 calibration coefficients, sent once after each successful BMP280 initialization.

Each supported type and version has a fixed decoded length defined by the detailed protocol specification. There is no length field in the header.

All multibyte integer fields, including the CRC field, use little-endian byte order.

The checksum algorithm is CRC-16/IBM-3740:

- width = 16;
- poly = 0x1021;
- init = 0xFFFF;
- refin = false;
- refout = false;
- xorout = 0x0000;
- check = 0x29B1.

The check value applies to the nine ASCII bytes of "123456789", without a terminating zero or newline. The expected CRC of an empty input is 0xFFFF.

The CRC covers every serialized byte of the common header and type-specific data, in message order. It excludes the CRC field itself, COBS code bytes, and the external zero delimiter. The CRC occupies the final two bytes before COBS encoding.

The formation order is: serialize header and data, calculate CRC, append its two little-endian bytes, COBS-encode the complete message including CRC, append 0x00.

The receiver skips unsupported frame types and protocol versions. It discards malformed COBS candidates, known messages with an incorrect decoded length, and messages that fail CRC validation. Empty segments between zero delimiters are ignored. Measurements from rejected or unsupported candidates are not used.

A new frame type is a compatible extension when the common framing rules and all existing type definitions remain unchanged. Adding, removing, reordering or changing the meaning of fields in an existing type requires a new protocol version. Changes to units, scales or sensor-status encodings also require a new version.

NORMAL may emit one short text line during startup. A zero delimiter is sent after that text and before the first binary frame. After the transition, NORMAL emits only binary frames, including error and diagnostic information. SELFTEST remains textual for its entire run, including measurements after the tests.

COBS was selected for its small, bounded overhead and straightforward boundary recovery. The marker-and-length alternative was rejected because a marker can occur inside data and requires more involved recovery from false candidates. SLIP was rejected because its expansion depends on the contents and can double the encoded body. A separate length field was omitted because COBS provides the received boundary and each supported type has a fixed expected decoded length.

**Consequences.** The host can attach mid-stream and resume at subsequent frame boundaries, but finding a delimiter does not validate a message. Losing a delimiter can merge two adjacent messages, so the format does not promise that every lost byte costs only one frame. Integrity checks and sensor validity remain separate: a message that passes CRC can still report an unusable measurement.

A host that misses CALIB can use valid compensated temperature and pressure from SAMPLE, but cannot independently verify BMP280 compensation from raw values until it obtains the coefficients. Host commands and requested retransmission are outside M6.

The detailed specification must still define the exact data layouts, numeric sensor-status codes, invalid-field contents, sequence and timestamp semantics, reset and wraparound rules, diagnostic reporting intervals, and maximum message sizes. These details and a complete reference frame must be documented and committed before implementation.

### D-013: Measurement bandwidth, freshness, validity and sensor recovery

- Date: 2026-11-30
- Status: accepted; refines D-008, D-009 and D-011; implemented in 9994726 and checked on the bench with the captures of 30 Nov and 1 Dec 2026 in the host repo, so the last sentence below describes the state of 30 Nov

**Context.** D-012 defines how measurements are transmitted and how the receiver establishes frame integrity. A frame that passes its CRC does not necessarily contain a usable measurement. A successful I2C transaction does not establish that a sensor is correctly configured, that its output registers have been updated since the previous read, or that its values accurately describe the physical quantity.

Three problems remained after M5:

- The MPU-6050 was read at 10 Hz with its widest filter setting, allowing high-frequency components to alias into the observed signal.
- The BMP280 conversion cycle and the application polling cycle are independent. Identical consecutive raw values do not establish whether a conversion was repeated or missed.
- A sensor reset can leave the device responding to I2C while its measurement configuration and output registers are no longer suitable. A failed initialization at boot can also leave the application permanently unable to collect measurements from that sensor.

The author investigated the first two problems in M6 steps 12 and 13 before selecting the final measurement policy.

**Decision.**

#### 1. MPU-6050 bandwidth

Use DLPF_CFG=6, written as 0x06 to CONFIG. Keep SMPLRT_DIV=0, the accelerometer range of ±2 g, the gyroscope range of ±250 °/s, and the nominal application polling period of 100 ms.

According to the MPU-6000/MPU-6050 Register Map rev. 4.2, sections 4.2 and 4.3, this configuration gives:

- Accelerometer bandwidth: 5 Hz.
- Gyroscope bandwidth: 5 Hz.
- Accelerometer filter delay: 19.0 ms.
- Gyroscope filter delay: 18.6 ms.
- Nominal sensor sample rate: 1 kHz with SMPLRT_DIV=0.

The author confirmed the configuration on the physical sensor by reading CONFIG at register 0x1A of device 0x68. The read returned `DRIVER_OK` and the value 0x06.

The experimental evidence is the stationary comparison between the new DLPF0 baseline and the DLPF6 capture:

| Axis | DLPF0 sample SD, counts | DLPF6 sample SD, counts |
|---|---:|---:|
| Accelerometer X | 54.19 | 29.67 |
| Accelerometer Y | 51.02 | 24.33 |
| Accelerometer Z | 73.96 | 14.18 |
| Gyroscope X | 9.65 | 6.52 |
| Gyroscope Y | 10.98 | 9.02 |
| Gyroscope Z | 12.28 | 11.47 |

An additional exploratory comparison of the final 900 samples in each capture showed reductions of approximately 5.0 to 5.8 times on the accelerometer axes and 5.3 to 6.4 times on the gyroscope axes. The full-capture results remain the primary measurements; the cause of the greater initial scatter in the DLPF6 capture is not established.

The approximate white-noise calculation using the typical accelerometer noise density of 400 µg/√Hz predicts 106 counts at 260 Hz and 15 counts at 5 Hz, with a reduction factor of about 7.2. This is an engineering approximation, not a guaranteed upper bound.

The narrower filter was selected because this telemetry application prioritizes stable measurements over capturing fast motion. The observed mean offsets remain approximately unchanged. No software bias correction or additional software filtering is introduced.

The filter reduces high-frequency content but does not guarantee complete elimination of aliasing at the application's 10 Hz polling rate.

The protocol timestamps are not corrected by subtracting the filter delay.

#### 2. BMP280 mode and freshness

Retain the configuration selected in D-011:

- Normal mode.
- Temperature oversampling ×2.
- Pressure oversampling ×16.
- Standby time 62.5 ms.
- IIR coefficient 4.
- CONFIG=0x28.
- CTRL_MEAS=0x57.

According to the BMP280 Data Sheet rev. 1.26, Tables 2, 11, 13 and 14, the conversion time for this configuration is typically 37.5 ms and at most 43.2 ms. The standby time has a maximum tolerance of ±25%.

The nominal conversion cycle is:

37.5 + 62.5 = 100 ms.

The calculated maximum cycle under the applicable datasheet conditions is:

43.2 + 62.5 × 1.25 = 121.325 ms.

This corresponds to a calculated minimum conversion rate of approximately 8.24 Hz under those conditions. The exact minimum cycle duration is not established by the published figures.

The measured adjacent raw-value repeats were:

| Capture | Pressure | Temperature | Both |
|---|---:|---:|---:|
| New DLPF0 baseline | 200/999 | 691/999 | 155/999 |
| DLPF6 stationary capture | 236/1201 | 847/1201 | 174/1201 |

Identical register values do not establish that the same conversion was read twice. Different conversion results can be numerically identical because of quantization, filtering and stable physical conditions.

A single observation of measuring=0 does not establish that a new conversion has completed since the previous application read. Observing a transition from measuring=1 to measuring=0 can establish completion of a conversion, but failure to observe such a transition does not establish that no conversion occurred.

The author rejected forced mode for M6 because a unique new barometer conversion for every SAMPLE is not required, while host-triggered conversion would complicate the scheduler.

The application continues reading the latest available register values without synchronizing its polling cycle to the sensor.

The calculated 121.325 ms maximum is a conversion-cycle bound for a correctly operating, continuously configured sensor under the applicable datasheet conditions. It is not a guaranteed end-to-end measurement-age bound at the receiver.

The IIR filter incorporates previous measurements. In the idealized coefficient-4 recurrence, a new input contributes one quarter of the output. A step reaches more than 95% of its final value after eleven conversion updates, approximately 1.1 s at the nominal conversion period.

Raw BMP values in the protocol are register values before software compensation, not necessarily unfiltered ADC results.

#### 3. Measurement validation in the sensor drivers

Keep sensor-specific register knowledge inside the respective sensor drivers, following D-009.

Every periodic measurement read must include verification of the relevant configuration fields.

The expected MPU-6050 configuration is:

| Register | Address | Configured value |
|---|---:|---:|
| SMPLRT_DIV | 0x19 | 0x00 |
| CONFIG | 0x1A | 0x06 |
| GYRO_CONFIG | 0x1B | 0x00 |
| ACCEL_CONFIG | 0x1C | 0x00 |
| PWR_MGMT_1 | 0x6B | 0x01 |
| PWR_MGMT_2 | 0x6C | 0x00 |

The expected BMP280 configuration is:

| Register | Address | Configured value |
|---|---:|---:|
| CTRL_MEAS | 0xF4 | 0x57 |
| CONFIG | 0xF5 | 0x28 |

Compare meaningful configuration fields against their expected settings. Do not require reserved bits to have a particular value.

The exact implementation masks are derived from the sensor register maps by the author.

The sensor-read contract is:

1. Read the measurement registers into a private temporary buffer.
2. Read and validate the relevant configuration registers after the measurement read.
3. Propagate the I2C error if a required transaction fails.
4. Reject the measurement if the configuration does not match the expected settings.
5. Publish the complete output structure only after all required reads and configuration checks succeed.

Add `DRIVER_INVALID_DATA` to the end of `status_t`. Preserve all existing numeric status values.

`DRIVER_INVALID_DATA` denotes data rejected by the required sensor-driver validation despite successful relevant bus transactions. In the present implementation, an unexpected sensor configuration is the reason for this result.

A failed read or failed validation leaves the caller's measurement output structure unchanged.

Checking configuration after the measurement read detects a reset preceding that read when the reset has changed the checked configuration. It does not make the separate transactions atomic, nor does it guarantee detection of every possible hardware failure or reset race.

The application does not use raw temperature equality to 0x80000, repeated measurements, acceleration magnitude or arbitrary physical plausibility thresholds as standalone rejection rules.

#### 4. Readiness and reinitialization

Readiness is maintained independently for each sensor.

Successful initialization establishes application readiness. Failed initialization leaves the corresponding sensor not ready.

When a ready sensor's measurement read fails because of an I2C error or an unexpected configuration:

- The current collection round records the actual final failure status.
- Only that sensor's readiness is cleared.
- Its measurement fields are zeroed according to the existing protocol rules.
- A reinitialization attempt becomes due after 1000 ms.

A compensation failure or unrepresentable measurement results in INVALID_DATA for that round without clearing readiness.

While a sensor is not ready, its periodic measurement read is skipped and the SAMPLE reports NOT_READY for it. The other sensor continues to be collected independently.

Initialization failures are not permanent. Retry initialization after 1000 ms, measured from completion of the unsuccessful operation. Retry indefinitely, with every individual attempt bounded.

Use independent retry timing for each sensor and the existing wrap-safe SysTick API. Initial I2C setup failure must not permanently prevent subsequent recovery attempts.

The 1000 ms retry interval is an application policy, not a sensor datasheet requirement.

Retain the existing MPU-6050 initialization delay. After successfully writing CTRL_MEAS during BMP280 initialization, allow at least 45 ms before declaring the initialization successful and the sensor ready for periodic measurements. This is a selected engineering margin over the specified maximum conversion time of 43.2 ms.

The initialization delay does not replace the configuration checks performed during measurement reads.

The scheduler remains cooperative. Bounded initialization and recovery operations may extend the intervals between performed collection rounds. No hard real-time sampling guarantee or synthetic catch-up sequence numbers are introduced.

#### 5. CALIB lifecycle

A successful BMP280 initialization, including a successful reinitialization, reads the calibration again.

In NORMAL mode, that initialization establishes a pending CALIB transmission under the existing rules of TELEMETRY.md sections 7.2 and 7.3.

If BMP readiness is lost before a pending CALIB transmission has been attempted, cancel that pending CALIB. Do not use the previous initialization's calibration to produce VALID BMP measurements while the sensor is not ready.

Maintain the invariant that a not-ready BMP must not have a pending CALIB.

A subsequent successful initialization establishes a new pending CALIB using the newly read coefficients.

Cancellation of a pending CALIB does not clear `need_boundary`. UART boundary recovery and sensor readiness are independent states.

The existing transmission policy is unchanged: a failed preliminary delimiter leaves CALIB pending, while a CALIB transmission that has actually been attempted is not automatically repeated.

Collection, sequence advancement and sensor accounting remain independent of transmission eligibility.

#### 6. Meaning of VALID

VALID means that:

- The sensor was ready for the attempted measurement.
- All required measurement and configuration reads succeeded.
- The checked configuration matched the expected settings.
- Required conversion or compensation succeeded.
- The resulting measurement fits the existing protocol fields.

VALID does not guarantee absolute physical accuracy, removal of bias, complete elimination of aliasing, a distinct physical conversion for every application poll, or an exact physical measurement time.

Preserve the existing protocol codes, zero-filling rules, sequence semantics, frame layouts, CRC and global protocol version.

**Consequences.** The application can distinguish unavailable sensors, transport failures and measurements rejected because the sensor configuration is unsuitable. A sensor that resets or becomes unavailable can recover without resetting the STM32 or permanently stopping telemetry.

The configuration checks add I2C traffic. With two contiguous MPU register reads of four and two bytes and one contiguous BMP register read of two bytes, the additional nominal bus cost is 153 SCL periods, approximately 1.53 ms at 100 kHz, excluding software overhead and clock stretching.

The narrowed MPU bandwidth reduces observed measurement scatter at the cost of attenuating fast motion and adding filter delay. The BMP280 continues to provide asynchronous, internally filtered measurements.

The timestamps still refer to completion of the corresponding driver call or to the decision to skip a read. The additional configuration checks are now included in the read-completion timing.

Reinitialization may temporarily increase sampling intervals. The existing diagnostics and SAMPLE statuses report outcomes, not an exact conversion age.

D-013 defines the accepted policy. Implementation and hardware verification of measurement rejection and automatic sensor recovery remain unfinished.
