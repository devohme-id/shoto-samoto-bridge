#pragma once
/**
 * Portable C++11/C++17 Serial Console Ring-Buffer, JSON Snapshot Builder,
 * and Safe CLI Command Classifier for Home Assistant MQTT Serial Monitor.
 *
 * Zero heap allocation (static ring buffer + bounded snprintf).
 */

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static constexpr size_t CONSOLE_MAX_MQTT_PAYLOAD = 1380u;
static constexpr size_t CONSOLE_CAP_LINES = 20u;
static constexpr size_t CONSOLE_MAX_LINE_CHARS = 224u;
static constexpr size_t CONSOLE_MAX_CMD_LEN = 48u;
static constexpr size_t CONSOLE_MAX_RES_LEN = 24u;

struct ConsoleSnapshot {
    uint32_t seq;
    uint32_t dropped;
    bool stream_enabled;
    bool maint_unlock;
    uint32_t maint_rem_s;
    char last_cmd[CONSOLE_MAX_CMD_LEN];
    char last_res[CONSOLE_MAX_RES_LEN];
    uint8_t line_count;
    char lines[CONSOLE_CAP_LINES][CONSOLE_MAX_LINE_CHARS];
};

enum ConsoleCmdVerdict : uint8_t {
    CONSOLE_CMD_INVALID = 0,
    CONSOLE_CMD_NOOP,
    CONSOLE_CMD_ALLOWED,
    CONSOLE_CMD_NEEDS_UNLOCK
};

namespace console_detail {

inline void copy_cstr_trunc(char* dst, size_t dst_cap, const char* src, size_t src_len) {
    if (!dst || dst_cap == 0u) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t n = (src_len < (dst_cap - 1u)) ? src_len : (dst_cap - 1u);
    if (n > 0u) std::memcpy(dst, src, n);
    dst[n] = '\0';
}

inline size_t escaped_json_str_len(const char* s) {
    if (!s) return 0u;
    size_t n = 0u;
    for (size_t i = 0u; s[i] != '\0'; ++i) {
        unsigned char uc = static_cast<unsigned char>(s[i]);
        if (uc == '"' || uc == '\\' || uc == '\n' || uc == '\r' || uc == '\t') {
            n += 2u;
        } else if (uc < 0x20u) {
            n += 6u;
        } else {
            n += 1u;
        }
    }
    return n;
}

inline bool append_raw_buf(char* out, size_t cap, size_t& pos, const char* s, size_t n) {
    if (pos + n >= cap) return false;
    if (n > 0u) std::memcpy(out + pos, s, n);
    pos += n;
    out[pos] = '\0';
    return true;
}

inline bool append_json_escaped(char* out, size_t cap, size_t& pos, const char* s) {
    if (!s) return true;
    for (size_t i = 0u; s[i] != '\0'; ++i) {
        unsigned char uc = static_cast<unsigned char>(s[i]);
        if (uc == '"') {
            if (!append_raw_buf(out, cap, pos, "\\\"", 2u)) return false;
        } else if (uc == '\\') {
            if (!append_raw_buf(out, cap, pos, "\\\\", 2u)) return false;
        } else if (uc == '\n') {
            if (!append_raw_buf(out, cap, pos, "\\n", 2u)) return false;
        } else if (uc == '\r') {
            if (!append_raw_buf(out, cap, pos, "\\r", 2u)) return false;
        } else if (uc == '\t') {
            if (!append_raw_buf(out, cap, pos, "\\t", 2u)) return false;
        } else if (uc < 0x20u) {
            char esc[7];
            std::snprintf(esc, sizeof(esc), "\\u%04X", static_cast<unsigned>(uc));
            if (!append_raw_buf(out, cap, pos, esc, 6u)) return false;
        } else {
            char ch = static_cast<char>(uc);
            if (!append_raw_buf(out, cap, pos, &ch, 1u)) return false;
        }
    }
    return true;
}

inline bool eq_str(const char* s, size_t len, const char* lit) {
    size_t l = std::strlen(lit);
    return len == l && std::memcmp(s, lit, l) == 0;
}

inline bool starts_with_str(const char* s, size_t len, const char* pfx) {
    size_t l = std::strlen(pfx);
    return len >= l && std::memcmp(s, pfx, l) == 0;
}

inline bool parse_pzem_addr_span(const char* s, size_t len) {
    while (len > 0u && (*s == ' ' || *s == '\t')) {
        ++s;
        --len;
    }
    if (len == 0u || len >= 16u) return false;
    char tmp[16];
    std::memcpy(tmp, s, len);
    tmp[len] = '\0';
    char* end = nullptr;
    unsigned long v = std::strtoul(tmp, &end, 0);
    return end && *end == '\0' && v >= 1ul && v <= 0xF8ul;
}

} // namespace console_detail

class SerialConsoleBuffer {
public:
    SerialConsoleBuffer()
        : head_(0u),
          count_(0u),
          cur_len_(0u),
          cur_ts_ms_(0u),
          seq_(0u),
          dropped_(0u),
          stream_enabled_(true),
          dirty_(false) {
        std::memset(ring_, 0, sizeof(ring_));
        cur_[0] = '\0';
        last_cmd_[0] = '\0';
        std::snprintf(last_res_, sizeof(last_res_), "IDLE");
    }

    void append_bytes(const char* data, size_t len, uint32_t now_ms) {
        if (!data || len == 0u) return;
        for (size_t i = 0u; i < len; ++i) {
            char c = data[i];
            if (c == '\r') continue;
            if (c == '\n') {
                if (cur_len_ > 0u) {
                    commit_current_line();
                }
                continue;
            }
            if (cur_len_ == 0u) {
                cur_ts_ms_ = now_ms;
                uint32_t sec = now_ms / 1000UL;
                uint32_t hh = (sec / 3600UL) % 100UL;
                uint32_t mm = (sec / 60UL) % 60UL;
                uint32_t ss = sec % 60UL;
                int w = std::snprintf(cur_, sizeof(cur_), "[%02lu:%02lu:%02lu] ",
                                      static_cast<unsigned long>(hh),
                                      static_cast<unsigned long>(mm),
                                      static_cast<unsigned long>(ss));
                cur_len_ = (w > 0 && static_cast<size_t>(w) < sizeof(cur_))
                    ? static_cast<size_t>(w)
                    : 0u;
            }
            unsigned char uc = static_cast<unsigned char>(c);
            char clean = (uc < 0x20u || uc == 0x7Fu) ? ' ' : c;
            if (cur_len_ < CONSOLE_MAX_LINE_CHARS - 1u) {
                cur_[cur_len_++] = clean;
                cur_[cur_len_] = '\0';
            }
            if (cur_len_ >= CONSOLE_MAX_LINE_CHARS - 1u) {
                commit_current_line();
            }
        }
    }

    void clear() {
        head_ = 0u;
        count_ = 0u;
        cur_len_ = 0u;
        cur_[0] = '\0';
        dropped_ = 0u;
        seq_++;
        std::snprintf(last_res_, sizeof(last_res_), "CLEARED");
        dirty_ = true;
    }

    void set_command_outcome(const char* cmd, const char* res) {
        if (cmd) {
            console_detail::copy_cstr_trunc(last_cmd_, sizeof(last_cmd_), cmd, std::strlen(cmd));
        }
        if (res) {
            console_detail::copy_cstr_trunc(last_res_, sizeof(last_res_), res, std::strlen(res));
        }
        dirty_ = true;
    }

    void set_stream_enabled(bool en) {
        stream_enabled_ = en;
        dirty_ = true;
    }

    bool is_stream_enabled() const { return stream_enabled_; }
    bool is_dirty() const { return dirty_; }
    uint32_t seq() const { return seq_; }

    void take_snapshot(ConsoleSnapshot& out, bool maint_unlock, uint32_t maint_rem_s, bool clear_dirty = true) {
        out.seq = seq_;
        out.dropped = dropped_;
        out.stream_enabled = stream_enabled_;
        out.maint_unlock = maint_unlock;
        out.maint_rem_s = maint_rem_s;
        std::memcpy(out.last_cmd, last_cmd_, sizeof(out.last_cmd));
        std::memcpy(out.last_res, last_res_, sizeof(out.last_res));
        out.line_count = static_cast<uint8_t>(count_);
        for (size_t i = 0u; i < count_; ++i) {
            size_t idx = (head_ + i) % CONSOLE_CAP_LINES;
            std::memcpy(out.lines[i], ring_[idx], CONSOLE_MAX_LINE_CHARS);
        }
        if (clear_dirty) dirty_ = false;
    }

private:
    void commit_current_line() {
        cur_[cur_len_] = '\0';
        size_t dst = (head_ + count_) % CONSOLE_CAP_LINES;
        if (count_ == CONSOLE_CAP_LINES) {
            head_ = (head_ + 1u) % CONSOLE_CAP_LINES;
            dropped_++;
        } else {
            count_++;
        }
        std::memcpy(ring_[dst], cur_, cur_len_ + 1u);
        cur_len_ = 0u;
        cur_[0] = '\0';
        seq_++;
        dirty_ = true;
    }

    char ring_[CONSOLE_CAP_LINES][CONSOLE_MAX_LINE_CHARS];
    size_t head_;
    size_t count_;
    char cur_[CONSOLE_MAX_LINE_CHARS];
    size_t cur_len_;
    uint32_t cur_ts_ms_;
    uint32_t seq_;
    uint32_t dropped_;
    bool stream_enabled_;
    bool dirty_;
    char last_cmd_[CONSOLE_MAX_CMD_LEN];
    char last_res_[CONSOLE_MAX_RES_LEN];
};

inline size_t build_console_state_json(
    const ConsoleSnapshot& snap, char* out, size_t cap,
    size_t max_bytes = CONSOLE_MAX_MQTT_PAYLOAD)
{
    if (!out || cap < 64u || max_bytes >= cap) return 0u;
    size_t pos = 0u;
    out[0] = '\0';

    char head_buf[192];
    int hw = std::snprintf(
        head_buf, sizeof(head_buf),
        "{\"seq\":%lu,\"dropped\":%lu,\"stream\":%s,\"maint_unlock\":%s,\"maint_rem_s\":%lu,\"last_cmd\":\"",
        static_cast<unsigned long>(snap.seq),
        static_cast<unsigned long>(snap.dropped),
        snap.stream_enabled ? "true" : "false",
        snap.maint_unlock ? "true" : "false",
        static_cast<unsigned long>(snap.maint_rem_s));
    if (hw <= 0 || static_cast<size_t>(hw) >= sizeof(head_buf)) return 0u;
    if (!console_detail::append_raw_buf(out, cap, pos, head_buf, static_cast<size_t>(hw))) return 0u;
    if (!console_detail::append_json_escaped(out, cap, pos, snap.last_cmd)) return 0u;
    if (!console_detail::append_raw_buf(out, cap, pos, "\",\"last_res\":\"", 14u)) return 0u;
    if (!console_detail::append_json_escaped(out, cap, pos, snap.last_res)) return 0u;
    if (!console_detail::append_raw_buf(out, cap, pos, "\",\"lines\":", 10u)) return 0u;

    // Reserve worst-case: 2 digits for lines + ,"log":" + "} = 13 bytes
    static constexpr size_t kTailFixed = 2u + 9u + 2u;
    if (pos + kTailFixed > max_bytes) return 0u;
    size_t log_budget = max_bytes - (pos + kTailFixed);

    size_t n_lines = (snap.line_count <= CONSOLE_CAP_LINES) ? snap.line_count : CONSOLE_CAP_LINES;
    size_t start_idx = n_lines;
    size_t used_log = 0u;
    for (size_t rev = n_lines; rev > 0u; --rev) {
        size_t i = rev - 1u;
        size_t elen = console_detail::escaped_json_str_len(snap.lines[i]);
        size_t sep = (start_idx < n_lines) ? 2u : 0u; // \n
        if (used_log + elen + sep <= log_budget) {
            used_log += elen + sep;
            start_idx = i;
        } else {
            break;
        }
    }
    size_t shown = n_lines - start_idx;
    char mid[24];
    int mw = std::snprintf(mid, sizeof(mid), "%u,\"log\":\"", static_cast<unsigned>(shown));
    if (mw <= 0 || static_cast<size_t>(mw) >= sizeof(mid)) return 0u;
    if (!console_detail::append_raw_buf(out, cap, pos, mid, static_cast<size_t>(mw))) return 0u;

    for (size_t i = start_idx; i < n_lines; ++i) {
        if (i > start_idx) {
            if (!console_detail::append_raw_buf(out, cap, pos, "\\n", 2u)) return 0u;
        }
        if (!console_detail::append_json_escaped(out, cap, pos, snap.lines[i])) return 0u;
    }
    if (!console_detail::append_raw_buf(out, cap, pos, "\"}", 2u)) return 0u;
    if (pos > max_bytes) return 0u;
    return pos;
}

inline ConsoleCmdVerdict classify_bridge_serial_command(
    const char* cmd, size_t len, bool maint_unlocked, bool is_preset = false)
{
    if (!cmd || len == 0u || len >= CONSOLE_MAX_CMD_LEN) return CONSOLE_CMD_INVALID;
    if (is_preset && console_detail::eq_str(cmd, len, "-- pilih --")) {
        return CONSOLE_CMD_NOOP;
    }
    if (console_detail::eq_str(cmd, len, "help") ||
        console_detail::eq_str(cmd, len, "status") ||
        console_detail::eq_str(cmd, len, "diag") ||
        console_detail::eq_str(cmd, len, "packs") ||
        console_detail::eq_str(cmd, len, "rescan") ||
        console_detail::eq_str(cmd, len, "cells") ||
        console_detail::eq_str(cmd, len, "celllog") ||
        console_detail::eq_str(cmd, len, "params") ||
        console_detail::eq_str(cmd, len, "params all")) {
        return CONSOLE_CMD_ALLOWED;
    }
    if (len == 8u && console_detail::starts_with_str(cmd, len, "params ") &&
        cmd[7] >= '1' && cmd[7] <= '4') {
        return CONSOLE_CMD_ALLOWED;
    }
    if (console_detail::eq_str(cmd, len, "raw") ||
        console_detail::eq_str(cmd, len, "batraw") ||
        console_detail::eq_str(cmd, len, "scan")) {
        return maint_unlocked ? CONSOLE_CMD_ALLOWED : CONSOLE_CMD_NEEDS_UNLOCK;
    }
    return CONSOLE_CMD_INVALID;
}

inline ConsoleCmdVerdict classify_energy_serial_command(
    const char* cmd, size_t len, bool maint_unlocked, bool is_preset = false)
{
    if (!cmd || len == 0u || len >= CONSOLE_MAX_CMD_LEN) return CONSOLE_CMD_INVALID;
    if (is_preset && console_detail::eq_str(cmd, len, "-- pilih --")) {
        return CONSOLE_CMD_NOOP;
    }
    if (console_detail::eq_str(cmd, len, "help") ||
        console_detail::eq_str(cmd, len, "status") ||
        console_detail::eq_str(cmd, len, "diag") ||
        console_detail::eq_str(cmd, len, "pins") ||
        console_detail::eq_str(cmd, len, "net") ||
        console_detail::eq_str(cmd, len, "mqtt") ||
        console_detail::eq_str(cmd, len, "mqtt republish") ||
        console_detail::eq_str(cmd, len, "poll") ||
        console_detail::eq_str(cmd, len, "loadpoll") ||
        console_detail::eq_str(cmd, len, "loaddbg") ||
        console_detail::eq_str(cmd, len, "autolog") ||
        console_detail::eq_str(cmd, len, "scan") ||
        console_detail::eq_str(cmd, len, "scan grid") ||
        console_detail::eq_str(cmd, len, "scan load") ||
        console_detail::eq_str(cmd, len, "scan pv")) {
        return CONSOLE_CMD_ALLOWED;
    }
    if (console_detail::eq_str(cmd, len, "grid")) {
        return CONSOLE_CMD_ALLOWED;
    }
    if (console_detail::starts_with_str(cmd, len, "grid ")) {
        return console_detail::parse_pzem_addr_span(cmd + 5, len - 5u)
            ? CONSOLE_CMD_ALLOWED : CONSOLE_CMD_INVALID;
    }
    if (console_detail::eq_str(cmd, len, "load")) {
        return CONSOLE_CMD_ALLOWED;
    }
    if (console_detail::starts_with_str(cmd, len, "load ")) {
        return console_detail::parse_pzem_addr_span(cmd + 5, len - 5u)
            ? CONSOLE_CMD_ALLOWED : CONSOLE_CMD_INVALID;
    }
    if (console_detail::eq_str(cmd, len, "pv")) {
        return CONSOLE_CMD_ALLOWED;
    }
    if (console_detail::starts_with_str(cmd, len, "pv ")) {
        return console_detail::parse_pzem_addr_span(cmd + 3, len - 3u)
            ? CONSOLE_CMD_ALLOWED : CONSOLE_CMD_INVALID;
    }
    if (console_detail::eq_str(cmd, len, "raw") ||
        console_detail::eq_str(cmd, len, "gridswap") ||
        console_detail::eq_str(cmd, len, "gridburst") ||
        console_detail::eq_str(cmd, len, "pvswap") ||
        console_detail::eq_str(cmd, len, "pvburst") ||
        console_detail::eq_str(cmd, len, "loadswap") ||
        console_detail::eq_str(cmd, len, "loadburst") ||
        console_detail::eq_str(cmd, len, "resetdiag") ||
        console_detail::eq_str(cmd, len, "reboot")) {
        return maint_unlocked ? CONSOLE_CMD_ALLOWED : CONSOLE_CMD_NEEDS_UNLOCK;
    }
    return CONSOLE_CMD_INVALID;
}
