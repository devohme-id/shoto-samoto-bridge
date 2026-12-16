#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace energy {

enum class Read : uint8_t { Ac, Pv, PvShunt };

inline uint8_t function(Read request) {
    return request == Read::PvShunt ? 0x03 : 0x04;
}

inline uint8_t registerCount(Read request) {
    return request == Read::Ac ? 10 : (request == Read::Pv ? 8 : 1);
}

inline uint16_t crc16(const uint8_t* bytes, size_t size) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < size; ++i) {
        crc ^= bytes[i];
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 1) ? static_cast<uint16_t>((crc >> 1) ^ 0xA001) : (crc >> 1);
        }
    }
    return crc;
}

inline void buildRequest(Read request, uint8_t address, uint8_t (&out)[8]) {
    out[0] = address;
    out[1] = function(request);
    out[2] = 0;
    out[3] = request == Read::PvShunt ? 3 : 0;
    out[4] = 0;
    out[5] = registerCount(request);
    const uint16_t crc = crc16(out, 6);
    out[6] = static_cast<uint8_t>(crc);
    out[7] = static_cast<uint8_t>(crc >> 8);
}

inline const char* responseError(const uint8_t* frame, size_t size, uint8_t address, Read request) {
    const uint8_t dataSize = 2 * registerCount(request);
    if (!frame || size != static_cast<size_t>(5 + dataSize)) return "length";
    if (frame[1] != function(request)) return "function";
    if (frame[2] != dataSize) return "byte_count";
    if (frame[0] == 0 || frame[0] > 0xF8 || (address != 0xF8 && frame[0] != address)) return "address";
    const uint16_t receivedCrc = frame[size - 2] | (uint16_t(frame[size - 1]) << 8);
    return receivedCrc == crc16(frame, size - 2) ? nullptr : "crc";
}

inline bool validResponse(const uint8_t* frame, size_t size, uint8_t address, Read request) {
    return responseError(frame, size, address, request) == nullptr;
}

inline uint16_t word(const uint8_t* data) {
    return (uint16_t(data[0]) << 8) | data[1];
}

inline uint32_t lowWordFirst(const uint8_t* data) {
    return word(data) | (uint32_t(word(data + 2)) << 16);
}

struct Sample {
    float voltageV = 0;
    float currentA = 0;
    float powerW = 0;
    uint32_t energyWh = 0;
    float frequencyHz = 0;
    float powerFactor = 0;
};

inline bool decodeAc(const uint8_t* frame, size_t size, uint8_t address, Sample& out) {
    if (!validResponse(frame, size, address, Read::Ac)) return false;
    const uint8_t* data = frame + 3;
    Sample sample;
    sample.voltageV = word(data) / 10.0f;
    sample.currentA = lowWordFirst(data + 2) / 1000.0f;
    sample.powerW = lowWordFirst(data + 6) / 10.0f;
    sample.energyWh = lowWordFirst(data + 10);
    sample.frequencyHz = word(data + 14) / 10.0f;
    sample.powerFactor = word(data + 16) / 100.0f;
    if (sample.voltageV < 80 || sample.voltageV > 260 || sample.currentA > 100 ||
        sample.powerW > 26000 || sample.frequencyHz < 45 || sample.frequencyHz > 65 ||
        sample.powerFactor > 1) return false;
    out = sample;
    return true;
}

inline void applyAcScale(Sample& sample, float scale) {
    if (scale <= 0.5f || scale >= 2.0f) return;
    if (scale > 0.9999f && scale < 1.0001f) return;
    sample.currentA *= scale;
    sample.powerW *= scale;
    const double scaledEnergy = static_cast<double>(sample.energyWh) * static_cast<double>(scale) + 0.5;
    if (scaledEnergy <= 0.0) {
        sample.energyWh = 0;
    } else if (scaledEnergy >= 4294967295.0) {
        sample.energyWh = 0xFFFFFFFFUL;
    } else {
        sample.energyWh = static_cast<uint32_t>(scaledEnergy);
    }
}

inline uint16_t shuntCodeRatedAmps(uint16_t code) {
    switch (code) {
        case 0: return 100;
        case 1: return 50;
        case 2: return 200;
        case 3: return 300;
        default: return 0;
    }
}

inline bool is100AmpShunt(const uint8_t* frame, size_t size, uint8_t address) {
    return validResponse(frame, size, address, Read::PvShunt) && word(frame + 3) == 0;
}

inline float shuntScaleFactor(uint16_t physicalShuntAmps, uint16_t meterShuntAmps) {
    if (physicalShuntAmps == 0 || meterShuntAmps == 0) return 1.0f;
    return static_cast<float>(physicalShuntAmps) / static_cast<float>(meterShuntAmps);
}

inline bool decodePvShuntCode(const uint8_t* frame, size_t size, uint8_t address, uint16_t& codeOut) {
    if (!validResponse(frame, size, address, Read::PvShunt)) return false;
    codeOut = word(frame + 3);
    return true;
}

inline const char* shuntCodeName(uint16_t code) {
    switch (code) {
        case 0: return "100A (0x0000)";
        case 1: return "50A (0x0001)";
        case 2: return "200A (0x0002)";
        case 3: return "300A (0x0003)";
        default: return "unknown";
    }
}

inline uint16_t decodeAcAlarm(const uint8_t* frame, size_t size) {
    if (!frame || size < 23) return 0;
    return word(frame + 3 + 18);
}

inline bool decodePvAlarms(const uint8_t* frame, size_t size, uint16_t& ovAlarm, uint16_t& uvAlarm) {
    if (!frame || size < 19) return false;
    ovAlarm = word(frame + 3 + 12);
    uvAlarm = word(frame + 3 + 14);
    return true;
}

inline size_t formatHexFrame(const uint8_t* bytes, size_t size, char* out, size_t outSize) {
    if (!out || outSize == 0) return 0;
    out[0] = '\0';
    if (!bytes || size == 0) return 0;
    size_t pos = 0;
    for (size_t i = 0; i < size; ++i) {
        const int n = std::snprintf(out + pos, outSize - pos, "%s%02X",
                                    i == 0 ? "" : " ", static_cast<unsigned>(bytes[i]));
        if (n <= 0) break;
        const size_t step = static_cast<size_t>(n);
        if (step >= outSize - pos) {
            pos = outSize - 1;
            break;
        }
        pos += step;
    }
    return pos;
}

inline bool decodePv(const uint8_t* frame, size_t size, uint8_t address, Sample& out,
                     uint16_t physicalShuntAmps = 100, uint16_t meterShuntAmps = 100) {
    if (!validResponse(frame, size, address, Read::Pv)) return false;
    if (physicalShuntAmps == 0 || meterShuntAmps == 0) return false;
    const uint8_t* data = frame + 3;
    const float voltageV = word(data) / 100.0f;
    const float rawCurrentA = word(data + 2) / 100.0f;
    const float rawPowerW = lowWordFirst(data + 4) / 10.0f;
    const uint32_t rawEnergyWh = lowWordFirst(data + 8);
    if (voltageV > 300.0f ||
        rawCurrentA > static_cast<float>(meterShuntAmps) ||
        rawPowerW > 300.0f * static_cast<float>(meterShuntAmps)) {
        return false;
    }
    Sample sample;
    sample.voltageV = voltageV;
    sample.currentA = (rawCurrentA * static_cast<float>(physicalShuntAmps)) / static_cast<float>(meterShuntAmps);
    sample.powerW = (rawPowerW * static_cast<float>(physicalShuntAmps)) / static_cast<float>(meterShuntAmps);
    const uint64_t scaledEnergy =
        (static_cast<uint64_t>(rawEnergyWh) * static_cast<uint64_t>(physicalShuntAmps) +
         static_cast<uint64_t>(meterShuntAmps / 2u)) /
        static_cast<uint64_t>(meterShuntAmps);
    sample.energyWh = scaledEnergy > 0xFFFFFFFFULL ? 0xFFFFFFFFUL : static_cast<uint32_t>(scaledEnergy);
    out = sample;
    return true;
}

inline int encodeAc(const Sample& sample, char* out, size_t size) {
    return std::snprintf(out, size,
                         "{\"ok\":true,\"reason\":\"ok\",\"voltage_v\":%.1f,\"current_a\":%.3f,\"power_w\":%.1f,"
                         "\"energy_wh\":%lu,\"frequency_hz\":%.1f,\"power_factor\":%.2f}",
                         sample.voltageV, sample.currentA, sample.powerW,
                         static_cast<unsigned long>(sample.energyWh), sample.frequencyHz, sample.powerFactor);
}

inline int encodePv(const Sample& sample, char* out, size_t size) {
    return std::snprintf(out, size,
                         "{\"ok\":true,\"reason\":\"ok\",\"voltage_v\":%.2f,\"current_a\":%.2f,"
                         "\"power_w\":%.1f,\"energy_wh\":%lu}",
                         sample.voltageV, sample.currentA, sample.powerW,
                         static_cast<unsigned long>(sample.energyWh));
}

} // namespace energy
