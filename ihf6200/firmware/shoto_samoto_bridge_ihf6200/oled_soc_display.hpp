#pragma once
/**
 * 0.96-inch I2C OLED (SSD1306 128x64) Battery SOC Display Driver
 * ===============================================================
 * - Tanpa ketergantungan library eksternal (hanya Wire.h bawaan ESP32 saat kompilasi firmware,
 *   dan 100% testable pada host C++11/17).
 * - Karakter numerik raksasa 62 px (mengisi hampir seluruh dimensi 128x64 px):
 *     * "100%"      -> 126 x 62 px (y = 1..62)
 *     * "10%..99%"  -> 124 x 62 px (y = 1..62)
 *     * "--%"       -> 124 x 62 px (saat belum ada telemetri BMS valid)
 *     * "0%..9%"    -> 116 x 62 px (terpusat horizontal, y = 1..62)
 * - Non-blocking / gagal aman: bila modul OLED tidak terpasang atau kabel terputus,
 *   driver menjadi no-op ringan tanpa menahan loop(), inv_bridge_task, atau bat_poll_task.
 */

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#ifdef ARDUINO
#include <Wire.h>
#endif

namespace oled_soc {

static constexpr int kWidth = 128;
static constexpr int kHeight = 64;
static constexpr int kPages = kHeight / 8;
static constexpr size_t kBufferBytes = static_cast<size_t>(kWidth) * static_cast<size_t>(kPages);

struct SocFramebuffer {
    uint8_t buf[kBufferBytes]{};

    void clear() {
        std::memset(buf, 0, sizeof(buf));
    }

    void setPixel(int x, int y, bool on = true) {
        if (x < 0 || x >= kWidth || y < 0 || y >= kHeight) return;
        const size_t idx = static_cast<size_t>(y >> 3) * static_cast<size_t>(kWidth) + static_cast<size_t>(x);
        const uint8_t mask = static_cast<uint8_t>(1u << (y & 7));
        if (on) {
            buf[idx] |= mask;
        } else {
            buf[idx] &= static_cast<uint8_t>(~mask);
        }
    }

    bool getPixel(int x, int y) const {
        if (x < 0 || x >= kWidth || y < 0 || y >= kHeight) return false;
        const size_t idx = static_cast<size_t>(y >> 3) * static_cast<size_t>(kWidth) + static_cast<size_t>(x);
        const uint8_t mask = static_cast<uint8_t>(1u << (y & 7));
        return (buf[idx] & mask) != 0u;
    }

    void fillRect(int x, int y, int w, int h, bool on = true) {
        if (w <= 0 || h <= 0) return;
        for (int yy = y; yy < y + h; ++yy) {
            for (int xx = x; xx < x + w; ++xx) {
                setPixel(xx, yy, on);
            }
        }
    }

    void fillRoundRect(int x, int y, int w, int h, int r, bool on = true) {
        if (w <= 0 || h <= 0) return;
        if (r <= 0) {
            fillRect(x, y, w, h, on);
            return;
        }
        const int max_r = (w < h ? w : h) / 2;
        if (r > max_r) r = max_r;
        const int r2 = r * r;
        for (int yy = y; yy < y + h; ++yy) {
            for (int xx = x; xx < x + w; ++xx) {
                int dx = 0;
                int dy = 0;
                if (xx < x + r) {
                    dx = (x + r) - xx;
                } else if (xx >= x + w - r) {
                    dx = xx - (x + w - r - 1);
                }
                if (yy < y + r) {
                    dy = (y + r) - yy;
                } else if (yy >= y + h - r) {
                    dy = yy - (y + h - r - 1);
                }
                if (dx == 0 || dy == 0 || (dx * dx + dy * dy) <= r2) {
                    setPixel(xx, yy, on);
                }
            }
        }
    }

    void fillCircle(int cx, int cy, int r, bool on = true) {
        if (r < 0) return;
        const int r2 = r * r;
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                if (dx * dx + dy * dy <= r2) {
                    setPixel(cx + dx, cy + dy, on);
                }
            }
        }
    }

    void drawThickLine(int x0, int y0, int x1, int y1, int radius, bool on = true) {
        const int dx = x1 - x0;
        const int dy = y1 - y0;
        const int steps_x = dx < 0 ? -dx : dx;
        const int steps_y = dy < 0 ? -dy : dy;
        const int steps = (steps_x > steps_y) ? steps_x : steps_y;
        if (steps == 0) {
            fillCircle(x0, y0, radius, on);
            return;
        }
        for (int i = 0; i <= steps; ++i) {
            const int px = x0 + (dx * i) / steps;
            const int py = y0 + (dy * i) / steps;
            fillCircle(px, py, radius, on);
        }
    }
};

inline int clamp_soc_percent(float soc_pct) {
    if (!std::isfinite(soc_pct)) return 0;
    if (soc_pct <= 0.0f) return 0;
    if (soc_pct >= 100.0f) return 100;
    return static_cast<int>(soc_pct + 0.5f);
}

inline size_t format_soc_text(bool has_telemetry, float soc_pct, char* out, size_t out_cap) {
    if (!out || out_cap < 4u) return 0u;
    if (!has_telemetry || !std::isfinite(soc_pct)) {
        std::snprintf(out, out_cap, "--%%");
        return std::strlen(out);
    }
    const int pct = clamp_soc_percent(soc_pct);
    std::snprintf(out, out_cap, "%d%%", pct);
    return std::strlen(out);
}

inline void draw_giant_digit(SocFramebuffer& fb, char ch, int x, int y, int w, int h, int t) {
    const int r = (t >= 8) ? 3 : 2;
    const int half_h = (h + t) / 2;
    const int ym = y + (h - t) / 2;
    const int y_bot = y + h - t;

    switch (ch) {
        case '0': {
            const int r_out = (w / 4 < 8) ? (w / 4) : 8;
            const int r_in = (r_out > t / 2) ? (r_out - t / 2) : 2;
            fb.fillRoundRect(x, y, w, h, r_out, true);
            fb.fillRoundRect(x + t, y + t, w - 2 * t, h - 2 * t, r_in, false);
            break;
        }
        case '1': {
            const int stem_x = x + (w - t) / 2 + 2;
            fb.fillRoundRect(stem_x, y, t, h, r, true);
            fb.drawThickLine(stem_x + t / 2, y + t / 2, x + t / 2, y + 12, t / 2, true);
            fb.fillRoundRect(x + 1, y_bot, w - 2, t, r, true);
            break;
        }
        case '2': {
            fb.fillRoundRect(x, y, w, t, r, true);
            fb.fillRoundRect(x + w - t, y, t, half_h, r, true);
            fb.fillRoundRect(x, ym, w, t, r, true);
            fb.fillRoundRect(x, ym, t, h - (ym - y), r, true);
            fb.fillRoundRect(x, y_bot, w, t, r, true);
            break;
        }
        case '3': {
            fb.fillRoundRect(x, y, w, t, r, true);
            fb.fillRoundRect(x + w - t, y, t, h, r, true);
            fb.fillRoundRect(x + 2, ym, w - 2, t, r, true);
            fb.fillRoundRect(x, y_bot, w, t, r, true);
            break;
        }
        case '4': {
            fb.fillRoundRect(x, y, t, half_h, r, true);
            fb.fillRoundRect(x, ym, w, t, r, true);
            fb.fillRoundRect(x + w - t, y, t, h, r, true);
            break;
        }
        case '5': {
            fb.fillRoundRect(x, y, w, t, r, true);
            fb.fillRoundRect(x, y, t, half_h, r, true);
            fb.fillRoundRect(x, ym, w, t, r, true);
            fb.fillRoundRect(x + w - t, ym, t, h - (ym - y), r, true);
            fb.fillRoundRect(x, y_bot, w, t, r, true);
            break;
        }
        case '6': {
            fb.fillRoundRect(x, y, w, t, r, true);
            fb.fillRoundRect(x, y, t, h, r, true);
            fb.fillRoundRect(x, ym, w, t, r, true);
            fb.fillRoundRect(x + w - t, ym, t, h - (ym - y), r, true);
            fb.fillRoundRect(x, y_bot, w, t, r, true);
            break;
        }
        case '7': {
            fb.fillRoundRect(x, y, w, t, r, true);
            fb.fillRoundRect(x, y, t, t + 6, r, true);
            fb.fillRoundRect(x + w - t, y, t, h, r, true);
            break;
        }
        case '8': {
            const int r_out = 7;
            const int upper_h = ym - (y + t);
            const int lower_h = y_bot - (ym + t);
            fb.fillRoundRect(x, y, w, h, r_out, true);
            fb.fillRoundRect(x + t, y + t, w - 2 * t, upper_h, 3, false);
            fb.fillRoundRect(x + t, ym + t, w - 2 * t, lower_h, 3, false);
            break;
        }
        case '9': {
            fb.fillRoundRect(x, y, w, t, r, true);
            fb.fillRoundRect(x, y, t, half_h, r, true);
            fb.fillRoundRect(x + w - t, y, t, h, r, true);
            fb.fillRoundRect(x, ym, w, t, r, true);
            fb.fillRoundRect(x, y_bot, w, t, r, true);
            break;
        }
        case '-': {
            fb.fillRoundRect(x + 2, ym, w - 4, t, r, true);
            break;
        }
        case '%': {
            const int ring_r = (w >= 46) ? 11 : ((w >= 36) ? 9 : 7);
            const int hole_r = (ring_r >= 10) ? 5 : ((ring_r >= 8) ? 4 : 3);
            const int slash_r = (w >= 46) ? 3 : 2;
            const int top_cx = x + ring_r + 1;
            const int top_cy = y + ring_r + 3;
            const int bot_cx = x + w - ring_r - 2;
            const int bot_cy = y + h - ring_r - 4;
            fb.fillCircle(top_cx, top_cy, ring_r, true);
            fb.fillCircle(top_cx, top_cy, hole_r, false);
            fb.fillCircle(bot_cx, bot_cy, ring_r, true);
            fb.fillCircle(bot_cx, bot_cy, hole_r, false);
            fb.drawThickLine(x + w - slash_r - 2, y + slash_r + 2,
                             x + slash_r + 2, y + h - slash_r - 3, slash_r, true);
            break;
        }
        default:
            break;
    }
}

inline void render_soc_screen(bool has_telemetry, float soc_pct, SocFramebuffer& fb) {
    fb.clear();
    char text[8];
    const size_t len = format_soc_text(has_telemetry, soc_pct, text, sizeof(text));
    if (len == 0u) return;

    const int y = 1;
    const int h = kHeight - 2; // 62 px vertikal penuh dari 64 px tinggi OLED

    if (len == 4u) {
        // "100%" -> 16 + 4 + 33 + 4 + 33 + 5 + 31 = 126 px dari 128 px
        const int widths[4] = {16, 33, 33, 31};
        const int gaps[3] = {4, 4, 5};
        int cur_x = 1;
        for (size_t i = 0u; i < 4u; ++i) {
            const int t = (i == 0u) ? 5 : 6;
            draw_giant_digit(fb, text[i], cur_x, y, widths[i], h, t);
            if (i < 3u) cur_x += widths[i] + gaps[i];
        }
    } else if (len == 3u) {
        // "10%..99%" atau "--%" -> 38 + 4 + 38 + 5 + 39 = 124 px dari 128 px
        const int widths[3] = {38, 38, 39};
        const int gaps[2] = {4, 5};
        int cur_x = 2;
        for (size_t i = 0u; i < 3u; ++i) {
            draw_giant_digit(fb, text[i], cur_x, y, widths[i], h, 8);
            if (i < 2u) cur_x += widths[i] + gaps[i];
        }
    } else if (len == 2u) {
        // "0%..9%" -> 56 + 10 + 50 = 116 px terpusat (x = 6..121)
        const int widths[2] = {56, 50};
        const int gap = 10;
        int cur_x = (kWidth - (widths[0] + gap + widths[1])) / 2;
        draw_giant_digit(fb, text[0], cur_x, y, widths[0], h, 10);
        draw_giant_digit(fb, text[1], cur_x + widths[0] + gap, y, widths[1], h, 10);
    }
}

#ifdef ARDUINO
class OledSocDisplay {
public:
    OledSocDisplay() = default;

    bool begin(int sda_pin, int scl_pin, uint8_t i2c_addr = 0x3C) {
        sda_pin_ = sda_pin;
        scl_pin_ = scl_pin;
        addr_ = i2c_addr;
        Wire.begin(sda_pin_, scl_pin_, 400000UL);
        Wire.setTimeOut(20);
        initialized_bus_ = true;
        return probeAndInit(millis());
    }

    bool update(bool has_telemetry, float soc_pct, uint32_t now_ms) {
        if (!initialized_bus_) return false;
        if (!online_) {
            if ((now_ms - last_probe_ms_) < kReprobeIntervalMs) return false;
            if (!probeAndInit(now_ms)) return false;
        }
        render_soc_screen(has_telemetry, soc_pct, next_fb_);
        if (has_flushed_ && std::memcmp(next_fb_.buf, flushed_fb_.buf, kBufferBytes) == 0) {
            return true;
        }
        if (!flushDirtyPages()) {
            online_ = false;
            has_flushed_ = false;
            return false;
        }
        std::memcpy(flushed_fb_.buf, next_fb_.buf, kBufferBytes);
        has_flushed_ = true;
        return true;
    }

    bool isOnline() const { return online_; }

private:
    static constexpr uint32_t kReprobeIntervalMs = 5000UL;

    bool probeAndInit(uint32_t now_ms) {
        last_probe_ms_ = now_ms;
        Wire.beginTransmission(addr_);
        if (Wire.endTransmission() != 0) {
            online_ = false;
            return false;
        }
        static constexpr uint8_t kInitCmds[] = {
            0xAE,       // Display OFF
            0xD5, 0x80, // Display clock divide ratio
            0xA8, 0x3F, // Multiplex ratio 64 lines
            0xD3, 0x00, // Display offset 0
            0x40,       // Start line 0
            0x8D, 0x14, // Enable internal charge pump
            0x20, 0x02, // Page addressing mode (untuk dirty page update cepat)
            0xA1,       // Segment remap 127..0
            0xC8,       // COM output scan remapped
            0xDA, 0x12, // COM pins hardware config (128x64)
            0x81, 0xCF, // Contrast maksimum bersih
            0xD9, 0xF1, // Pre-charge period
            0xDB, 0x40, // VCOMH deselect level
            0xA4,       // Output follows RAM content
            0xA6,       // Normal (non-inverted) display
            0x2E,       // Deactivate scroll
            0xAF        // Display ON
        };
        if (!sendCommands(kInitCmds, sizeof(kInitCmds))) {
            online_ = false;
            return false;
        }
        online_ = true;
        has_flushed_ = false;
        return true;
    }

    bool sendCommand(uint8_t cmd) {
        Wire.beginTransmission(addr_);
        Wire.write(0x00);
        Wire.write(cmd);
        return Wire.endTransmission() == 0;
    }

    bool sendCommands(const uint8_t* cmds, size_t count) {
        for (size_t i = 0u; i < count; ++i) {
            if (!sendCommand(cmds[i])) return false;
        }
        return true;
    }

    bool flushDirtyPages() {
        for (int page = 0; page < kPages; ++page) {
            const size_t offset = static_cast<size_t>(page) * static_cast<size_t>(kWidth);
            if (has_flushed_ &&
                std::memcmp(&next_fb_.buf[offset], &flushed_fb_.buf[offset], kWidth) == 0) {
                continue;
            }
            const uint8_t page_cmds[3] = {
                static_cast<uint8_t>(0xB0u | static_cast<uint8_t>(page)),
                0x00u,
                0x10u,
            };
            if (!sendCommands(page_cmds, sizeof(page_cmds))) return false;
            for (int col = 0; col < kWidth; col += 16) {
                Wire.beginTransmission(addr_);
                Wire.write(0x40);
                Wire.write(&next_fb_.buf[offset + static_cast<size_t>(col)], 16u);
                if (Wire.endTransmission() != 0) return false;
            }
        }
        return true;
    }

    int sda_pin_ = 21;
    int scl_pin_ = 22;
    uint8_t addr_ = 0x3C;
    bool initialized_bus_ = false;
    bool online_ = false;
    bool has_flushed_ = false;
    uint32_t last_probe_ms_ = 0u;
    SocFramebuffer next_fb_{};
    SocFramebuffer flushed_fb_{};
};
#endif

} // namespace oled_soc
