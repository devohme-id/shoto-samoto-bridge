#pragma once
/**
 * Portable C++11/C++17 Home Assistant MQTT Codec & Discovery Builder
 * for Samoto Energy Monitor (PZEM-004T V3 + PZEM-017).
 *
 * Zero Arduino String / heap allocation; payload <= 1400 bytes.
 */

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "serial_console.hpp"

static constexpr size_t ENERGY_HA_MAX_PAYLOAD = 1400u;
static constexpr uint32_t ENERGY_MAINT_UNLOCK_TIMEOUT_MS = 300000UL;

enum EnergyHaActionType : uint8_t {
    ENERGY_ACT_NONE = 0,
    ENERGY_ACT_INVALID,
    ENERGY_ACT_DENIED_LOCKED,
    ENERGY_ACT_SET_MAINT_UNLOCK,
    ENERGY_ACT_SET_SERIAL_STREAM,
    ENERGY_ACT_SERIAL_CLEAR,
    ENERGY_ACT_SERIAL_PRESET_NOOP,
    ENERGY_ACT_SERIAL_CMD
};

struct EnergyHaActionCmd {
    EnergyHaActionType type = ENERGY_ACT_NONE;
    bool bool_val = false;
    char text_val[CONSOLE_MAX_CMD_LEN] = "";
};

namespace energy_ha_detail {

inline void trim_span(const char* s, const char*& start, size_t& len) {
    if (!s) {
        start = "";
        len = 0u;
        return;
    }
    size_t n = std::strlen(s);
    size_t a = 0u;
    while (a < n && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (n > a && std::isspace(static_cast<unsigned char>(s[n - 1u]))) --n;
    start = s + a;
    len = n - a;
}

inline bool eq_nocase(const char* s, size_t len, const char* lit) {
    size_t l = std::strlen(lit);
    if (len != l) return false;
    for (size_t i = 0u; i < len; ++i) {
        if (std::tolower(static_cast<unsigned char>(s[i])) !=
            std::tolower(static_cast<unsigned char>(lit[i]))) {
            return false;
        }
    }
    return true;
}

inline bool parse_bool(const char* s, size_t len, bool& out_b) {
    if (eq_nocase(s, len, "ON") || eq_nocase(s, len, "1") || eq_nocase(s, len, "true")) {
        out_b = true;
        return true;
    }
    if (eq_nocase(s, len, "OFF") || eq_nocase(s, len, "0") || eq_nocase(s, len, "false")) {
        out_b = false;
        return true;
    }
    return false;
}

inline bool parse_button(const char* s, size_t len) {
    return len == 0u ||
           eq_nocase(s, len, "PRESS") ||
           eq_nocase(s, len, "1") ||
           eq_nocase(s, len, "ON") ||
           eq_nocase(s, len, "true");
}

enum EnergyDiscType : uint8_t {
    EDISC_BINARY_SENSOR = 0,
    EDISC_SENSOR,
    EDISC_TEXT,
    EDISC_SELECT,
    EDISC_SWITCH,
    EDISC_BUTTON
};

inline const char* disc_component(EnergyDiscType t) {
    switch (t) {
        case EDISC_BINARY_SENSOR: return "binary_sensor";
        case EDISC_SENSOR:        return "sensor";
        case EDISC_TEXT:          return "text";
        case EDISC_SELECT:        return "select";
        case EDISC_SWITCH:        return "switch";
        case EDISC_BUTTON:        return "button";
        default:                  return "sensor";
    }
}

struct EnergyDiscDesc {
    EnergyDiscType type;
    const char* obj_id;
    const char* name;
    const char* state_subtopic;
    const char* val_tpl;
    const char* unit;
    const char* dev_class;
    const char* state_class;
    const char* ent_cat;
    const char* cmd_suffix;
    const char* payload_press;
    const char* select_options_json;
    bool has_json_attrs;
    bool is_availability_entity;
};

static const EnergyDiscDesc kEnergyDiscovery[] = {
    {EDISC_BINARY_SENSOR, "connectivity",       "Koneksi monitor",       "status",  nullptr, nullptr, "connectivity", nullptr, "diagnostic", nullptr, nullptr, nullptr, false, true},
    {EDISC_SENSOR,        "serial_console",     "Serial Console",        "console", "{{ value_json.seq ~ ' | ' ~ value_json.last_res }}", nullptr, nullptr, nullptr, "diagnostic", nullptr, nullptr, nullptr, true, false},
    {EDISC_TEXT,          "serial_cmd",         "Serial Command",        "console", "{{ value_json.last_cmd }}", nullptr, nullptr, nullptr, "config", "serial_cmd", nullptr, nullptr, false, false},
    {EDISC_SELECT,        "serial_preset",      "Serial Quick Command",  "console", "{{ '-- pilih --' }}", nullptr, nullptr, nullptr, "config", "serial_preset", nullptr, "[\"-- pilih --\",\"help\",\"status\",\"diag\",\"pins\",\"net\",\"poll\",\"loadpoll\",\"loaddbg\",\"autolog\",\"grid\",\"load\",\"pv\",\"scan\",\"scan grid\",\"scan load\",\"scan pv\"]", false, false},
    {EDISC_SWITCH,        "serial_stream",      "Serial Live Stream",    "console", "{{ 'ON' if value_json.stream else 'OFF' }}", nullptr, nullptr, nullptr, "config", "serial_stream", nullptr, nullptr, false, false},
    {EDISC_BUTTON,        "serial_clear",       "Serial Clear Console",  nullptr,   nullptr, nullptr, nullptr, nullptr, "diagnostic", "serial_clear", "PRESS", nullptr, false, false},
    {EDISC_SWITCH,        "sw_maint_unlock",    "Maintenance Unlock",    "console", "{{ 'ON' if value_json.maint_unlock else 'OFF' }}", nullptr, nullptr, nullptr, "config", "maint_unlock", nullptr, nullptr, false, false},
    {EDISC_SENSOR,        "maint_unlock_rem_s", "Maint Unlock Remaining","console", "{{ value_json.maint_rem_s }}", "s", "duration", "measurement", "diagnostic", nullptr, nullptr, nullptr, false, false}
};

static constexpr size_t kEnergyDiscoveryCount =
    sizeof(kEnergyDiscovery) / sizeof(kEnergyDiscovery[0]);

} // namespace energy_ha_detail

inline bool parse_energy_ha_command(
    const char* suffix, const char* payload, bool maint_unlocked, EnergyHaActionCmd& out)
{
    out = EnergyHaActionCmd{};
    if (!suffix || !suffix[0] || !payload) {
        out.type = ENERGY_ACT_INVALID;
        return false;
    }

    const char* ps = nullptr;
    size_t plen = 0u;
    energy_ha_detail::trim_span(payload, ps, plen);

    if (std::strcmp(suffix, "maint_unlock") == 0) {
        bool b = false;
        if (!energy_ha_detail::parse_bool(ps, plen, b)) {
            out.type = ENERGY_ACT_INVALID;
            return false;
        }
        out.type = ENERGY_ACT_SET_MAINT_UNLOCK;
        out.bool_val = b;
        return true;
    }
    if (std::strcmp(suffix, "serial_stream") == 0) {
        bool b = false;
        if (!energy_ha_detail::parse_bool(ps, plen, b)) {
            out.type = ENERGY_ACT_INVALID;
            return false;
        }
        out.type = ENERGY_ACT_SET_SERIAL_STREAM;
        out.bool_val = b;
        return true;
    }
    if (std::strcmp(suffix, "serial_clear") == 0) {
        if (!energy_ha_detail::parse_button(ps, plen)) {
            out.type = ENERGY_ACT_INVALID;
            return false;
        }
        out.type = ENERGY_ACT_SERIAL_CLEAR;
        return true;
    }
    if (std::strcmp(suffix, "serial_cmd") == 0 || std::strcmp(suffix, "serial_preset") == 0) {
        const bool is_preset = (std::strcmp(suffix, "serial_preset") == 0);
        if (plen >= sizeof(out.text_val)) {
            out.type = ENERGY_ACT_INVALID;
            return false;
        }
        if (plen > 0u) std::memcpy(out.text_val, ps, plen);
        out.text_val[plen] = '\0';
        const ConsoleCmdVerdict v = classify_energy_serial_command(ps, plen, maint_unlocked, is_preset);
        if (v == CONSOLE_CMD_NOOP) {
            out.type = ENERGY_ACT_SERIAL_PRESET_NOOP;
            return true;
        }
        if (v == CONSOLE_CMD_ALLOWED) {
            out.type = ENERGY_ACT_SERIAL_CMD;
            return true;
        }
        out.type = (v == CONSOLE_CMD_NEEDS_UNLOCK) ? ENERGY_ACT_DENIED_LOCKED : ENERGY_ACT_INVALID;
        return false;
    }

    out.type = ENERGY_ACT_INVALID;
    return false;
}

inline bool append_raw_lit(char* out, size_t cap, size_t& pos, const char* lit) {
    return console_detail::append_raw_buf(out, cap, pos, lit, std::strlen(lit));
}

inline size_t energy_discovery_entity_count() {
    return energy_ha_detail::kEnergyDiscoveryCount;
}

inline bool build_energy_discovery_payload(
    size_t idx,
    const char* dev_id, const char* dev_name, const char* topic_pfx, const char* sw_ver,
    char* topic_out, size_t topic_cap, char* payload_out, size_t payload_cap)
{
    if (!dev_id || !dev_id[0] || !dev_name || !dev_name[0] ||
        !topic_pfx || !topic_pfx[0] || !sw_ver || !sw_ver[0] ||
        !topic_out || topic_cap == 0u || !payload_out || payload_cap == 0u) {
        return false;
    }
    if (idx >= energy_ha_detail::kEnergyDiscoveryCount) return false;

    const energy_ha_detail::EnergyDiscDesc& desc = energy_ha_detail::kEnergyDiscovery[idx];
    const char* comp = energy_ha_detail::disc_component(desc.type);
    int tw = std::snprintf(topic_out, topic_cap, "homeassistant/%s/%s/%s/config",
                           comp, dev_id, desc.obj_id);
    if (tw <= 0 || static_cast<size_t>(tw) >= topic_cap) {
        topic_out[0] = '\0';
        return false;
    }

    char uid[128];
    char deid[144];
    char st_topic[128];
    char avail_topic[128];
    std::snprintf(uid, sizeof(uid), "%s_%s", dev_id, desc.obj_id);
    std::snprintf(deid, sizeof(deid), "%s.%s_%s", comp, dev_id, desc.obj_id);
    std::snprintf(avail_topic, sizeof(avail_topic), "%s/status", topic_pfx);

    size_t pos = 0u;
    payload_out[0] = '\0';
    if (!append_raw_lit(payload_out, payload_cap, pos, "{\"name\":\"")) return false;
    if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, desc.name)) return false;
    if (!append_raw_lit(payload_out, payload_cap, pos, "\",\"unique_id\":\"")) return false;
    if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, uid)) return false;
    if (!append_raw_lit(payload_out, payload_cap, pos, "\",\"default_entity_id\":\"")) return false;
    if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, deid)) return false;
    if (!append_raw_lit(payload_out, payload_cap, pos, "\"")) return false;

    if (desc.is_availability_entity) {
        if (!append_raw_lit(payload_out, payload_cap, pos,
                ",\"payload_on\":\"online\",\"payload_off\":\"offline\"")) return false;
    } else {
        if (!append_raw_lit(payload_out, payload_cap, pos, ",\"availability_topic\":\"")) return false;
        if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, avail_topic)) return false;
        if (!append_raw_lit(payload_out, payload_cap, pos,
                "\",\"payload_available\":\"online\",\"payload_not_available\":\"offline\"")) return false;
    }

    if (desc.state_subtopic) {
        std::snprintf(st_topic, sizeof(st_topic), "%s/%s", topic_pfx, desc.state_subtopic);
        if (!append_raw_lit(payload_out, payload_cap, pos, ",\"state_topic\":\"")) return false;
        if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, st_topic)) return false;
        if (!append_raw_lit(payload_out, payload_cap, pos, "\"")) return false;
        if (desc.has_json_attrs) {
            if (!append_raw_lit(payload_out, payload_cap, pos, ",\"json_attributes_topic\":\"")) return false;
            if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, st_topic)) return false;
            if (!append_raw_lit(payload_out, payload_cap, pos, "\"")) return false;
        }
    }
    if (desc.val_tpl) {
        if (!append_raw_lit(payload_out, payload_cap, pos, ",\"value_template\":\"")) return false;
        if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, desc.val_tpl)) return false;
        if (!append_raw_lit(payload_out, payload_cap, pos, "\"")) return false;
    }
    if (desc.unit) {
        if (!append_raw_lit(payload_out, payload_cap, pos, ",\"unit_of_measurement\":\"")) return false;
        if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, desc.unit)) return false;
        if (!append_raw_lit(payload_out, payload_cap, pos, "\"")) return false;
    }
    if (desc.dev_class) {
        if (!append_raw_lit(payload_out, payload_cap, pos, ",\"device_class\":\"")) return false;
        if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, desc.dev_class)) return false;
        if (!append_raw_lit(payload_out, payload_cap, pos, "\"")) return false;
    }
    if (desc.state_class) {
        if (!append_raw_lit(payload_out, payload_cap, pos, ",\"state_class\":\"")) return false;
        if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, desc.state_class)) return false;
        if (!append_raw_lit(payload_out, payload_cap, pos, "\"")) return false;
    }
    if (desc.ent_cat) {
        if (!append_raw_lit(payload_out, payload_cap, pos, ",\"entity_category\":\"")) return false;
        if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, desc.ent_cat)) return false;
        if (!append_raw_lit(payload_out, payload_cap, pos, "\"")) return false;
    }
    if (desc.cmd_suffix) {
        char cmd_topic[128];
        std::snprintf(cmd_topic, sizeof(cmd_topic), "%s/cmd/%s", topic_pfx, desc.cmd_suffix);
        if (!append_raw_lit(payload_out, payload_cap, pos, ",\"command_topic\":\"")) return false;
        if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, cmd_topic)) return false;
        if (!append_raw_lit(payload_out, payload_cap, pos, "\"")) return false;
    }
    if (desc.type == energy_ha_detail::EDISC_BUTTON && desc.payload_press) {
        if (!append_raw_lit(payload_out, payload_cap, pos, ",\"payload_press\":\"")) return false;
        if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, desc.payload_press)) return false;
        if (!append_raw_lit(payload_out, payload_cap, pos, "\"")) return false;
    } else if (desc.type == energy_ha_detail::EDISC_SWITCH) {
        if (!append_raw_lit(payload_out, payload_cap, pos,
                ",\"payload_on\":\"ON\",\"payload_off\":\"OFF\",\"state_on\":\"ON\",\"state_off\":\"OFF\"")) return false;
    } else if (desc.type == energy_ha_detail::EDISC_SELECT && desc.select_options_json) {
        if (!append_raw_lit(payload_out, payload_cap, pos, ",\"options\":")) return false;
        if (!console_detail::append_raw_buf(payload_out, payload_cap, pos, desc.select_options_json,
                                            std::strlen(desc.select_options_json))) return false;
    } else if (desc.type == energy_ha_detail::EDISC_TEXT) {
        char text_meta[64];
        int tm = std::snprintf(text_meta, sizeof(text_meta), ",\"min\":0,\"max\":%u,\"mode\":\"text\"",
                               static_cast<unsigned>(CONSOLE_MAX_CMD_LEN - 1u));
        if (tm <= 0 || !console_detail::append_raw_buf(payload_out, payload_cap, pos, text_meta, static_cast<size_t>(tm))) {
            return false;
        }
    }

    if (!append_raw_lit(payload_out, payload_cap, pos, ",\"device\":{\"identifiers\":[\"")) return false;
    if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, dev_id)) return false;
    if (!append_raw_lit(payload_out, payload_cap, pos, "\"],\"name\":\"")) return false;
    if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, dev_name)) return false;
    if (!append_raw_lit(payload_out, payload_cap, pos,
            "\",\"manufacturer\":\"Peacefair\",\"model\":\"PZEM-004T V3 / PZEM-017\",\"sw_version\":\"")) return false;
    if (!console_detail::append_json_escaped(payload_out, payload_cap, pos, sw_ver)) return false;
    if (!append_raw_lit(payload_out, payload_cap, pos, "\"}}")) return false;

    if (pos > ENERGY_HA_MAX_PAYLOAD) {
        topic_out[0] = '\0';
        payload_out[0] = '\0';
        return false;
    }
    return true;
}
