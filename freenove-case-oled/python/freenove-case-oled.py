# Copyright (c) 2026, David Young.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

# Freenove Computer Case Kit for Raspberry Pi 5 (FNK0100) on QNX 8.0: a status
# screen on the case's 0.96" SSD1306 OLED (128x64, I2C 0x3C) with the time, host
# name, IP address, CPU and case temperature, the case fan duty cycles read from
# the case's GPIO board (an MCU at I2C 0x21), and the QNX version. The same
# readings are printed to the console.
#
# Usage: python3 freenove-case-oled.py [seconds]   (default: run until Ctrl-C)

import ctypes
import os
import socket
import subprocess
import sys
import time

BUS = 1             # I2C bus number (/dev/i2c1)
OLED_ADDR = 0x3C    # SSD1306 OLED
CASE_ADDR = 0x21    # Freenove GPIO board MCU

WIDTH = 128
PAGES = 8           # 64 rows, 8 rows per page

# Case MCU read registers (from Freenove's api_expansion.py)
REG_FAN0_DUTY_READ = 0xF9   # fan 1 duty cycle, 0-255
REG_FAN1_DUTY_READ = 0xFA   # fan 2 duty cycle, 0-255
REG_TEMP_READ = 0xFC        # case temperature, deg C

# SSD1306 control bytes: what follows is commands or display data
OLED_CMD = 0x00
OLED_DATA = 0x40

# Classic 5x7 ASCII font: 5 columns per character, bit 0 at the top, 0x20..0x7F.
FONT5X7 = [
    [0x00,0x00,0x00,0x00,0x00],
    [0x00,0x00,0x5f,0x00,0x00],
    [0x00,0x07,0x00,0x07,0x00],
    [0x14,0x7f,0x14,0x7f,0x14],
    [0x24,0x2a,0x7f,0x2a,0x12],
    [0x23,0x13,0x08,0x64,0x62],
    [0x36,0x49,0x55,0x22,0x50],
    [0x00,0x05,0x03,0x00,0x00],
    [0x00,0x1c,0x22,0x41,0x00],
    [0x00,0x41,0x22,0x1c,0x00],
    [0x14,0x08,0x3e,0x08,0x14],
    [0x08,0x08,0x3e,0x08,0x08],
    [0x00,0x50,0x30,0x00,0x00],
    [0x08,0x08,0x08,0x08,0x08],
    [0x00,0x60,0x60,0x00,0x00],
    [0x20,0x10,0x08,0x04,0x02],
    [0x3e,0x51,0x49,0x45,0x3e],
    [0x00,0x42,0x7f,0x40,0x00],
    [0x42,0x61,0x51,0x49,0x46],
    [0x21,0x41,0x45,0x4b,0x31],
    [0x18,0x14,0x12,0x7f,0x10],
    [0x27,0x45,0x45,0x45,0x39],
    [0x3c,0x4a,0x49,0x49,0x30],
    [0x01,0x71,0x09,0x05,0x03],
    [0x36,0x49,0x49,0x49,0x36],
    [0x06,0x49,0x49,0x29,0x1e],
    [0x00,0x36,0x36,0x00,0x00],
    [0x00,0x56,0x36,0x00,0x00],
    [0x08,0x14,0x22,0x41,0x00],
    [0x14,0x14,0x14,0x14,0x14],
    [0x00,0x41,0x22,0x14,0x08],
    [0x02,0x01,0x51,0x09,0x06],
    [0x32,0x49,0x79,0x41,0x3e],
    [0x7e,0x11,0x11,0x11,0x7e],
    [0x7f,0x49,0x49,0x49,0x36],
    [0x3e,0x41,0x41,0x41,0x22],
    [0x7f,0x41,0x41,0x22,0x1c],
    [0x7f,0x49,0x49,0x49,0x41],
    [0x7f,0x09,0x09,0x09,0x01],
    [0x3e,0x41,0x49,0x49,0x7a],
    [0x7f,0x08,0x08,0x08,0x7f],
    [0x00,0x41,0x7f,0x41,0x00],
    [0x20,0x40,0x41,0x3f,0x01],
    [0x7f,0x08,0x14,0x22,0x41],
    [0x7f,0x40,0x40,0x40,0x40],
    [0x7f,0x02,0x0c,0x02,0x7f],
    [0x7f,0x04,0x08,0x10,0x7f],
    [0x3e,0x41,0x41,0x41,0x3e],
    [0x7f,0x09,0x09,0x09,0x06],
    [0x3e,0x41,0x51,0x21,0x5e],
    [0x7f,0x09,0x19,0x29,0x46],
    [0x46,0x49,0x49,0x49,0x31],
    [0x01,0x01,0x7f,0x01,0x01],
    [0x3f,0x40,0x40,0x40,0x3f],
    [0x1f,0x20,0x40,0x20,0x1f],
    [0x3f,0x40,0x38,0x40,0x3f],
    [0x63,0x14,0x08,0x14,0x63],
    [0x07,0x08,0x70,0x08,0x07],
    [0x61,0x51,0x49,0x45,0x43],
    [0x00,0x7f,0x41,0x41,0x00],
    [0x02,0x04,0x08,0x10,0x20],
    [0x00,0x41,0x41,0x7f,0x00],
    [0x04,0x02,0x01,0x02,0x04],
    [0x40,0x40,0x40,0x40,0x40],
    [0x00,0x01,0x02,0x04,0x00],
    [0x20,0x54,0x54,0x54,0x78],
    [0x7f,0x48,0x44,0x44,0x38],
    [0x38,0x44,0x44,0x44,0x20],
    [0x38,0x44,0x44,0x48,0x7f],
    [0x38,0x54,0x54,0x54,0x18],
    [0x08,0x7e,0x09,0x01,0x02],
    [0x0c,0x52,0x52,0x52,0x3e],
    [0x7f,0x08,0x04,0x04,0x78],
    [0x00,0x44,0x7d,0x40,0x00],
    [0x20,0x40,0x44,0x3d,0x00],
    [0x7f,0x10,0x28,0x44,0x00],
    [0x00,0x41,0x7f,0x40,0x00],
    [0x7c,0x04,0x18,0x04,0x78],
    [0x7c,0x08,0x04,0x04,0x78],
    [0x38,0x44,0x44,0x44,0x38],
    [0x7c,0x14,0x14,0x14,0x08],
    [0x08,0x14,0x14,0x18,0x7c],
    [0x7c,0x08,0x04,0x04,0x08],
    [0x48,0x54,0x54,0x54,0x20],
    [0x04,0x3f,0x44,0x40,0x20],
    [0x3c,0x40,0x40,0x20,0x7c],
    [0x1c,0x20,0x40,0x20,0x1c],
    [0x3c,0x40,0x30,0x40,0x3c],
    [0x44,0x28,0x10,0x28,0x44],
    [0x0c,0x50,0x50,0x50,0x3c],
    [0x44,0x64,0x54,0x4c,0x44],
    [0x00,0x08,0x36,0x41,0x00],
    [0x00,0x00,0x7f,0x00,0x00],
    [0x00,0x41,0x36,0x08,0x00],
    [0x08,0x08,0x2a,0x1c,0x08],
    [0x08,0x1c,0x2a,0x08,0x08],
]

class I2C:
    """Plain I2C writes and reads through the QNX I2C driver's devctl() interface.

    The smbus module that ships with QNX can't be used here: its read_byte() returns
    the address of its buffer instead of the byte it read, its combined
    read_byte_data() returns zeros from the case MCU, and it has no plain
    multi-byte write.
    """

    DCMD_I2C_SEND = 0x80100505      # __DIOT(_DCMD_MISC, 5, i2c_send_t)
    DCMD_I2C_RECV = 0xC0100506      # __DIOTF(_DCMD_MISC, 6, i2c_recv_t)
    I2C_ADDRFMT_7BIT = 2

    class Header(ctypes.Structure):  # i2c_send_t / i2c_recv_t from <hw/i2c.h>
        _fields_ = [("addr", ctypes.c_uint32), ("fmt", ctypes.c_uint32),
                    ("len", ctypes.c_uint32), ("stop", ctypes.c_uint32)]

    def __init__(self, bus_number):
        self.fd = os.open("/dev/i2c%d" % bus_number, os.O_RDWR)
        self.libc = ctypes.CDLL(None, use_errno=True)
        self.libc.devctl.argtypes = [ctypes.c_int, ctypes.c_uint, ctypes.c_void_p,
                                     ctypes.c_size_t, ctypes.c_void_p]

    def _devctl(self, cmd, addr, payload, length):
        hdr_size = ctypes.sizeof(self.Header)
        buf = ctypes.create_string_buffer(hdr_size + length)
        hdr = self.Header.from_buffer(buf)
        hdr.addr, hdr.fmt, hdr.len, hdr.stop = addr, self.I2C_ADDRFMT_7BIT, length, 1
        buf[hdr_size:hdr_size + len(payload)] = payload
        err = self.libc.devctl(self.fd, cmd, buf, len(buf), None)
        if err:
            raise OSError(err, os.strerror(err))
        return buf.raw[hdr_size:]

    def write(self, addr, data):
        """One I2C write transaction, ended with a stop."""
        self._devctl(self.DCMD_I2C_SEND, addr, bytes(data), len(data))

    def read(self, addr, count):
        """One I2C read transaction of count bytes, ended with a stop."""
        return self._devctl(self.DCMD_I2C_RECV, addr, b"", count)

    def close(self):
        os.close(self.fd)


bus = I2C(BUS)
frame = [[0] * WIDTH for _ in range(PAGES)]


def oled_commands(cmds):
    bus.write(OLED_ADDR, [OLED_CMD] + list(cmds))


def oled_init():
    oled_commands([
        0xAE,             # display off while configuring
        0xD5, 0x80,       # clock divide
        0xA8, 0x3F,       # multiplex: 64 rows
        0xD3, 0x00,       # no display offset
        0x40,             # start line 0
        0x8D, 0x14,       # charge pump on
        0x20, 0x00,       # horizontal addressing mode
        0xA1, 0xC8,       # segment remap + COM scan direction: upright in the case
        0xDA, 0x12,       # COM pins for 128x64
        0x81, 0xCF,       # contrast
        0xD9, 0xF1,       # pre-charge period
        0xDB, 0x40,       # VCOMH level
        0xA4, 0xA6,       # show RAM contents, normal (not inverted)
        0xAF,             # display on
    ])


def oled_show():
    """Sends the whole frame, 32 bytes per I2C write."""
    oled_commands([0x21, 0, WIDTH - 1, 0x22, 0, PAGES - 1])
    flat = [b for page in frame for b in page]
    for off in range(0, len(flat), 32):
        bus.write(OLED_ADDR, [OLED_DATA] + flat[off:off + 32])


def clear():
    for page in frame:
        page[:] = [0] * WIDTH


def draw_text(page, x, text, big=False):
    """Draws text at a page (text row) and pixel column; big = twice the size over two pages."""
    for ch in text:
        if x >= WIDTH:
            break
        code = ord(ch) if 0x20 <= ord(ch) <= 0x7F else ord('?')
        for col, bits in enumerate(FONT5X7[code - 0x20]):
            if not big:
                if x + col < WIDTH:
                    frame[page][x + col] = bits
                continue
            # double each bit vertically (2 pages) and each column horizontally
            tall = 0
            for b in range(8):
                if bits & (1 << b):
                    tall |= 3 << (2 * b)
            for dx in range(2):
                cx = x + 2 * col + dx
                if cx < WIDTH and page + 1 < PAGES:
                    frame[page][cx] = tall & 0xFF
                    frame[page + 1][cx] = tall >> 8
        x += 12 if big else 6


def case_read(reg):
    """Reads one register of the case MCU.

    It needs the register write and the read as two separate I2C transactions with
    a short pause between them: a combined write-then-read (a repeated start)
    returns zeros from it.
    """
    try:
        bus.write(CASE_ADDR, [reg])
        time.sleep(0.002)
        return bus.read(CASE_ADDR, 1)[0]
    except OSError:
        return None


def cpu_temp():
    """CPU temperature in deg C from vcgencmd, or None."""
    try:
        out = subprocess.run(["vcgencmd", "measure_temp"], capture_output=True, text=True).stdout
        return float(out.strip().split("=")[1].rstrip("'C"))
    except (OSError, IndexError, ValueError):
        return None


def ip_address():
    """The address of the interface that would reach the network (no packet is sent)."""
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.connect(("10.255.255.255", 1))
            return s.getsockname()[0]
    except OSError:
        return "no network"


def draw_status():
    now = time.localtime()
    clear()
    draw_text(0, (WIDTH - 8 * 12) // 2, time.strftime("%H:%M:%S", now), big=True)
    draw_text(2, 0, socket.gethostname())
    draw_text(3, 0, ip_address())

    cpu, case = cpu_temp(), case_read(REG_TEMP_READ)
    if case is None:
        temps = "case board: no reply"
    elif cpu is None:
        temps = "Case %dC" % case
    else:
        temps = "CPU %.1fC Case %dC" % (cpu, case)
    draw_text(4, 0, temps)

    fan0, fan1 = case_read(REG_FAN0_DUTY_READ), case_read(REG_FAN1_DUTY_READ)
    fans = ""
    if fan0 is not None and fan1 is not None:
        fans = "Fans %d%% %d%%" % (fan0 * 100 // 255, fan1 * 100 // 255)
        draw_text(5, 0, fans)

    u = os.uname()
    draw_text(6, 0, "%s %s" % (u.sysname, u.release))
    draw_text(7, 0, time.strftime("%a %Y-%m-%d", now))
    print(time.strftime("%H:%M:%S", now), temps, fans, flush=True)


def main():
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 0
    try:
        oled_init()
    except OSError:
        sys.exit("No SSD1306 OLED at 0x%02X on /dev/i2c%d: check the wiring" % (OLED_ADDR, BUS))

    n = 0
    try:
        while seconds == 0 or n < seconds:
            draw_status()
            oled_show()
            time.sleep(1 - time.time() % 1)   # until the next second, so the clock never skips one
            n += 1
    except KeyboardInterrupt:
        pass
    finally:
        # Leave the display blank and off
        clear()
        oled_show()
        oled_commands([0xAE])
        bus.close()


if __name__ == "__main__":
    main()
