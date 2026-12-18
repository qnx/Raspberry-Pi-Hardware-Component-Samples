/*
 * Copyright (c) 2026, David Young.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/*
 * Freenove Computer Case Kit for Raspberry Pi 5 (FNK0100) on QNX 8.0:
 * a status screen on the case's 0.96" SSD1306 OLED (128x64, I2C 0x3C) with the
 * time, host name, IP address, CPU and case temperature, the case fan duty
 * cycles read from the case's GPIO board (an MCU at I2C 0x21), and the QNX version.
 *
 * Both devices are on I2C bus 1 (GPIO 2/3). The case MCU is only read here:
 * its fan and LED settings stay as they are.
 *
 * Usage: freenove-case-oled [seconds]   (default: run until Ctrl-C)
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <sys/utsname.h>
#include <sys/socket.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "rpi_i2c.h"

#define BUS 1               // I2C bus number (/dev/i2c1)
#define OLED_ADDR 0x3C      // SSD1306 OLED
#define CASE_ADDR 0x21      // Freenove GPIO board MCU

#define WIDTH 128
#define PAGES 8             // 64 rows, 8 rows per page

// Case MCU read registers (from Freenove's api_expansion.py)
#define REG_FAN0_DUTY_READ     0xF9  // fan 1 duty cycle, 0-255
#define REG_FAN1_DUTY_READ     0xFA  // fan 2 duty cycle, 0-255
#define REG_TEMP_READ          0xFC  // case temperature, deg C

// SSD1306 control bytes: what follows is commands or display data
#define OLED_CMD  0x00
#define OLED_DATA 0x40

static uint8_t fb[PAGES][WIDTH];        // the frame, one bit per pixel
static volatile sig_atomic_t running = 1;

static void on_signal(int sig) { (void)sig; running = 0; }

/* Classic 5x7 ASCII font: 5 columns per character, bit 0 at the top, 0x20..0x7F. */
static const uint8_t font5x7[96][5] = {
    {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5f,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},
    {0x14,0x7f,0x14,0x7f,0x14},{0x24,0x2a,0x7f,0x2a,0x12},{0x23,0x13,0x08,0x64,0x62},
    {0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},{0x00,0x1c,0x22,0x41,0x00},
    {0x00,0x41,0x22,0x1c,0x00},{0x14,0x08,0x3e,0x08,0x14},{0x08,0x08,0x3e,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},
    {0x20,0x10,0x08,0x04,0x02},{0x3e,0x51,0x49,0x45,0x3e},{0x00,0x42,0x7f,0x40,0x00},
    {0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4b,0x31},{0x18,0x14,0x12,0x7f,0x10},
    {0x27,0x45,0x45,0x45,0x39},{0x3c,0x4a,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1e},{0x00,0x36,0x36,0x00,0x00},
    {0x00,0x56,0x36,0x00,0x00},{0x08,0x14,0x22,0x41,0x00},{0x14,0x14,0x14,0x14,0x14},
    {0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x51,0x09,0x06},{0x32,0x49,0x79,0x41,0x3e},
    {0x7e,0x11,0x11,0x11,0x7e},{0x7f,0x49,0x49,0x49,0x36},{0x3e,0x41,0x41,0x41,0x22},
    {0x7f,0x41,0x41,0x22,0x1c},{0x7f,0x49,0x49,0x49,0x41},{0x7f,0x09,0x09,0x09,0x01},
    {0x3e,0x41,0x49,0x49,0x7a},{0x7f,0x08,0x08,0x08,0x7f},{0x00,0x41,0x7f,0x41,0x00},
    {0x20,0x40,0x41,0x3f,0x01},{0x7f,0x08,0x14,0x22,0x41},{0x7f,0x40,0x40,0x40,0x40},
    {0x7f,0x02,0x0c,0x02,0x7f},{0x7f,0x04,0x08,0x10,0x7f},{0x3e,0x41,0x41,0x41,0x3e},
    {0x7f,0x09,0x09,0x09,0x06},{0x3e,0x41,0x51,0x21,0x5e},{0x7f,0x09,0x19,0x29,0x46},
    {0x46,0x49,0x49,0x49,0x31},{0x01,0x01,0x7f,0x01,0x01},{0x3f,0x40,0x40,0x40,0x3f},
    {0x1f,0x20,0x40,0x20,0x1f},{0x3f,0x40,0x38,0x40,0x3f},{0x63,0x14,0x08,0x14,0x63},
    {0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43},{0x00,0x7f,0x41,0x41,0x00},
    {0x02,0x04,0x08,0x10,0x20},{0x00,0x41,0x41,0x7f,0x00},{0x04,0x02,0x01,0x02,0x04},
    {0x40,0x40,0x40,0x40,0x40},{0x00,0x01,0x02,0x04,0x00},{0x20,0x54,0x54,0x54,0x78},
    {0x7f,0x48,0x44,0x44,0x38},{0x38,0x44,0x44,0x44,0x20},{0x38,0x44,0x44,0x48,0x7f},
    {0x38,0x54,0x54,0x54,0x18},{0x08,0x7e,0x09,0x01,0x02},{0x0c,0x52,0x52,0x52,0x3e},
    {0x7f,0x08,0x04,0x04,0x78},{0x00,0x44,0x7d,0x40,0x00},{0x20,0x40,0x44,0x3d,0x00},
    {0x7f,0x10,0x28,0x44,0x00},{0x00,0x41,0x7f,0x40,0x00},{0x7c,0x04,0x18,0x04,0x78},
    {0x7c,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},{0x7c,0x14,0x14,0x14,0x08},
    {0x08,0x14,0x14,0x18,0x7c},{0x7c,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x20},
    {0x04,0x3f,0x44,0x40,0x20},{0x3c,0x40,0x40,0x20,0x7c},{0x1c,0x20,0x40,0x20,0x1c},
    {0x3c,0x40,0x30,0x40,0x3c},{0x44,0x28,0x10,0x28,0x44},{0x0c,0x50,0x50,0x50,0x3c},
    {0x44,0x64,0x54,0x4c,0x44},{0x00,0x08,0x36,0x41,0x00},{0x00,0x00,0x7f,0x00,0x00},
    {0x00,0x41,0x36,0x08,0x00},{0x08,0x08,0x2a,0x1c,0x08},{0x08,0x1c,0x2a,0x08,0x08},
};

static int oled_commands(const uint8_t *cmds, uint8_t n)
{
    return smbus_write_block_data(BUS, OLED_ADDR, OLED_CMD, cmds, n);
}

static int oled_init(void)
{
    static const uint8_t seq[] = {
        0xAE,             // display off while configuring
        0xD5, 0x80,       // clock divide
        0xA8, 0x3F,       // multiplex: 64 rows
        0xD3, 0x00,       // no display offset
        0x40,             // start line 0
        0x8D, 0x14,       // charge pump on
        0x20, 0x00,       // horizontal addressing mode
        0xA1, 0xC8,       // segment remap + COM scan direction: upright in the case
        0xDA, 0x12,       // COM pins for 128x64
        0x81, 0xCF,       // contrast
        0xD9, 0xF1,       // pre-charge period
        0xDB, 0x40,       // VCOMH level
        0xA4, 0xA6,       // show RAM contents, normal (not inverted)
        0xAF,             // display on
    };
    return oled_commands(seq, sizeof(seq));
}

/* Sends the whole frame, 32 bytes per I2C write. */
static int oled_show(void)
{
    static const uint8_t window[] = { 0x21, 0, WIDTH - 1, 0x22, 0, PAGES - 1 };
    if (oled_commands(window, sizeof(window)) != I2C_SUCCESS)
        return -1;
    const uint8_t *p = &fb[0][0];
    for (int off = 0; off < WIDTH * PAGES; off += 32)
        if (smbus_write_block_data(BUS, OLED_ADDR, OLED_DATA, p + off, 32) != I2C_SUCCESS)
            return -1;
    return 0;
}

/* Draws text at a page (text row) and pixel column; big = twice the size over two pages. */
static void draw_text(int page, int x, const char *s, int big)
{
    for (; *s && x < WIDTH; s++) {
        char c = (*s < 0x20 || *s > 0x7F) ? '?' : *s;
        const uint8_t *glyph = font5x7[c - 0x20];
        for (int col = 0; col < 5; col++) {
            uint8_t bits = glyph[col];
            if (!big) {
                if (x + col < WIDTH)
                    fb[page][x + col] = bits;
                continue;
            }
            // double each bit vertically (2 pages) and each column horizontally
            uint16_t tall = 0;
            for (int b = 0; b < 8; b++)
                if (bits & (1 << b))
                    tall |= 3 << (2 * b);
            for (int dx = 0; dx < 2; dx++) {
                int cx = x + 2 * col + dx;
                if (cx < WIDTH && page + 1 < PAGES) {
                    fb[page][cx] = tall & 0xFF;
                    fb[page + 1][cx] = tall >> 8;
                }
            }
        }
        x += big ? 12 : 6;
    }
}

/*
 * Reads one register of the case MCU. It needs the register write and the read as
 * two separate I2C transactions with a short pause between them: a combined
 * write-then-read (smbus_read_byte_data, a repeated start) returns zeros from it.
 */
static int case_read(uint8_t reg, uint8_t *value)
{
    if (smbus_write_byte(BUS, CASE_ADDR, reg) != I2C_SUCCESS)
        return -1;
    usleep(2000);
    return smbus_read_byte(BUS, CASE_ADDR, value) == I2C_SUCCESS ? 0 : -1;
}

/* CPU temperature in tenths of a degree C from vcgencmd, or -1000 if unavailable. */
static int cpu_temp_tenths(void)
{
    FILE *p = popen("vcgencmd measure_temp 2>/dev/null", "r");
    if (!p)
        return -1000;
    char line[64] = "";
    int whole, tenth, t = -1000;
    if (fgets(line, sizeof(line), p) && sscanf(line, "temp=%d.%d", &whole, &tenth) == 2)
        t = whole * 10 + tenth;
    pclose(p);
    return t;
}

/* The first IPv4 address that isn't loopback. */
static void ip_address(char *out, size_t n)
{
    struct ifaddrs *list, *ifa;
    snprintf(out, n, "no network");
    if (getifaddrs(&list) != 0)
        return;
    for (ifa = list; ifa; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET)
            continue;
        struct in_addr a = ((struct sockaddr_in *)ifa->ifa_addr)->sin_addr;
        if ((ntohl(a.s_addr) >> 24) == 127)
            continue;
        inet_ntop(AF_INET, &a, out, n);
        break;
    }
    freeifaddrs(list);
}

static void draw_status(void)
{
    char line[32], host[32] = "", ip[32];
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);

    memset(fb, 0, sizeof(fb));

    strftime(line, sizeof(line), "%H:%M:%S", &tm);          // pages 0-1: the time, big
    draw_text(0, (WIDTH - 8 * 12) / 2, line, 1);

    gethostname(host, sizeof(host) - 1);
    draw_text(2, 0, host, 0);
    ip_address(ip, sizeof(ip));
    draw_text(3, 0, ip, 0);

    int cpu = cpu_temp_tenths();
    uint8_t case_temp, fan0, fan1;
    int case_ok = case_read(REG_TEMP_READ, &case_temp) == 0;
    if (cpu > -1000 && case_ok)
        snprintf(line, sizeof(line), "CPU %d.%dC Case %uC", cpu / 10, cpu % 10, case_temp);
    else if (case_ok)
        snprintf(line, sizeof(line), "Case %uC", case_temp);
    else
        snprintf(line, sizeof(line), "case board: no reply");
    draw_text(4, 0, line, 0);

    if (case_read(REG_FAN0_DUTY_READ, &fan0) == 0 && case_read(REG_FAN1_DUTY_READ, &fan1) == 0) {
        snprintf(line, sizeof(line), "Fans %u%% %u%%", fan0 * 100 / 255, fan1 * 100 / 255);
        draw_text(5, 0, line, 0);
    }
    struct utsname u;
    if (uname(&u) == 0) {
        snprintf(line, sizeof(line), "%s %s", u.sysname, u.release);
        draw_text(6, 0, line, 0);
    }

    strftime(line, sizeof(line), "%a %Y-%m-%d", &tm);
    draw_text(7, 0, line, 0);
}

int main(int argc, char *argv[])
{
    int seconds = argc > 1 ? atoi(argv[1]) : 0;

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    if (oled_init() != I2C_SUCCESS) {
        fprintf(stderr, "No SSD1306 OLED at 0x%02X on /dev/i2c%d: check the wiring\n", OLED_ADDR, BUS);
        return 1;
    }

    for (int n = 0; running && (seconds == 0 || n < seconds); n++) {
        draw_status();
        if (oled_show() != 0)
            fprintf(stderr, "OLED write failed\n");
        // wait for the start of the next second, so the clock never skips one
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        usleep((1000000000L - ts.tv_nsec) / 1000);
    }

    // Leave the display blank and off
    memset(fb, 0, sizeof(fb));
    oled_show();
    static const uint8_t off[] = { 0xAE };
    oled_commands(off, sizeof(off));

    smbus_cleanup(BUS);
    return 0;
}
