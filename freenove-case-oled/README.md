# Freenove Case OLED and Fan Status Hardware Sample

This sample shows a live status screen on the 0.96" OLED display of the
[Freenove Computer Case Kit for Raspberry Pi 5](https://github.com/Freenove/Freenove_Computer_Case_Kit_for_Raspberry_Pi)
(FNK0100), using QNX 8.0 on a Raspberry Pi 5.

It also reads the case temperature and the two case fan speeds from the case's GPIO board, which has its own
microcontroller on the I2C bus.

## Features
- Initializes the SSD1306 OLED controller (128x64 pixels) over I2C
- Draws text with a built-in 5x7 font, in normal and double size
- Shows the time (large, updated every second), host name, IP address, CPU and case temperature, case fan duty
  cycles, QNX version and date
- Reads the case GPIO board without changing its fan or LED settings
- Blanks and turns off the display on exit (Ctrl-C)
- The Python version also prints the readings to the console

## Hardware Requirements

- Raspberry Pi 5
- Freenove Computer Case Kit for Raspberry Pi 5 (FNK0100), which includes:
  - a 0.96" SSD1306 OLED module (I2C address 0x3C)
  - the GPIO board, with its fan, LED and temperature microcontroller (I2C address 0x21)

Any other 128x64 SSD1306 I2C OLED works for the display part of the sample.

## I2C Devices

Both devices are on I2C bus 1 (`/dev/i2c1`, GPIO 2 and GPIO 3), which is available in the QNX quick start image.

| Address | Device                     | Used for                                  |
|---------|----------------------------|-------------------------------------------|
| 0x3C    | SSD1306 OLED (128x64)      | The status screen                         |
| 0x21    | Freenove GPIO board MCU    | Case temperature, fan duty cycles (read)  |

### Case GPIO board registers

Register numbers are from Freenove's `Code/api_expansion.py`. This sample only reads; the write registers are
listed for reference.

| Register | Access | Contents                                             |
|----------|--------|------------------------------------------------------|
| 0x03     | write  | LED mode                                             |
| 0x04     | write  | Fan mode                                             |
| 0x06     | write  | Fan duty cycles                                      |
| 0x07     | write  | Fan temperature thresholds (low, high)               |
| 0xF6     | read   | LED mode                                             |
| 0xF7     | read   | Fan mode                                             |
| 0xF9     | read   | Fan 1 duty cycle, 0-255                              |
| 0xFA     | read   | Fan 2 duty cycle, 0-255                              |
| 0xFB     | read   | Fan temperature thresholds (low, high), deg C        |
| 0xFC     | read   | Case temperature, deg C                              |

**Reading the GPIO board:** write the register number in one I2C transaction (ending with a stop), wait about
2 ms, then read the value in a second transaction. A combined write-then-read with a repeated start (for example
`smbus_read_byte_data()` in `common/rpi_i2c`) returns 0 from this microcontroller.

## Pin Configuration

The OLED connects to the 1x4 pin header labelled for the OLED on the case's GPIO board, with the 4-wire cable
from the kit:

| OLED Pin | GPIO Board Pin |
|----------|----------------|
| GND      | GND            |
| VCC      | VCC (3.3V)     |
| SCL      | SCL            |
| SDA      | SDA            |

Match the labels pin for pin. In the case the OLED is mounted face down, so in Freenove's photos the cable looks
crossed over even though each pin goes to the pin with the same label.

If the display stays dark and I2C bus 1 stops responding, check that SDA is not held low: a badly seated
connector on the OLED side can do this and hang the whole bus, including the GPIO board.

## Picture

The sample running in the case, with the GPIO board on the left, the camera below the OLED and the DSI touch
display on the right:

<img src="./freenove-case-oled.png" width="50%" />

## Building and Running

### C

The C version uses the I2C client library in [common/rpi_i2c](../common/rpi_i2c).

```bash
cd freenove-case-oled/c
make all
./build/aarch64le-debug/freenove-case-oled        # until Ctrl-C
./build/aarch64le-debug/freenove-case-oled 30     # for 30 seconds
```

### Python

```bash
python3 freenove-case-oled/python/freenove-case-oled.py
```

The Python version talks to the I2C driver directly with `devctl()` through `ctypes`. The `smbus` module in the
QNX 8.0 image can't be used for the GPIO board: its `read_byte()` returns the address of its result buffer
instead of the byte it read, and its `read_byte_data()` does the combined read that the board answers with 0.

Both versions run as a user in the `i2c` group (such as `qnxuser` in the quick start image).

Stop any other program that drives the OLED first (for example, a status display started at boot), so that two
programs do not draw on it at the same time.

### Time zone

The quick start image runs on UTC. To show local time, set `TZ` first, for example for US Eastern time:

```bash
export TZ=EST5EDT,M3.2.0,M11.1.0
```

## Notes

- The CPU temperature comes from `vcgencmd measure_temp`. If `vcgencmd` is not available, only the case
  temperature is shown.
- The display is set up upright for the case, where the OLED is mounted face down. On a module mounted the other
  way, change `0xA1, 0xC8` in the initialization sequence to `0xA0, 0xC0`.
