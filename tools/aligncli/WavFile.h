// Minimal WAV reader/writer for the CLI harness (PCM 16/24/32-bit and IEEE float 32-bit).
// Header-only, no dependencies. Not used by the plugin.
#pragma once
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace alignpro::wav {

struct Audio {
    double sampleRate = 48000.0;
    int numChannels = 0;
    std::vector<std::vector<float>> channels;   ///< de-interleaved
    size_t numSamples() const { return channels.empty() ? 0 : channels[0].size(); }
};

namespace detail {
inline uint32_t rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
inline uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline void wr32(std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back((uint8_t)(x >> (8 * i))); }
inline void wr16(std::vector<uint8_t>& v, uint16_t x) { v.push_back((uint8_t)x); v.push_back((uint8_t)(x >> 8)); }
} // namespace detail

inline bool read(const std::string& path, Audio& out, std::string& error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { error = "cannot open " + path; return false; }
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(d.data() + 8, "WAVE", 4) != 0) {
        error = "not a RIFF/WAVE file: " + path; return false;
    }
    uint16_t format = 0, channels = 0, bits = 0;
    uint32_t rate = 0;
    const uint8_t* data = nullptr; uint32_t dataSize = 0;
    size_t pos = 12;
    while (pos + 8 <= d.size()) {
        const uint8_t* id = d.data() + pos;
        const uint32_t size = detail::rd32(id + 4);
        const uint8_t* body = id + 8;
        if (std::memcmp(id, "fmt ", 4) == 0 && size >= 16) {
            format = detail::rd16(body); channels = detail::rd16(body + 2);
            rate = detail::rd32(body + 4); bits = detail::rd16(body + 14);
            if (format == 0xFFFE && size >= 26) format = detail::rd16(body + 24);   // WAVE_FORMAT_EXTENSIBLE
        } else if (std::memcmp(id, "data", 4) == 0) {
            data = body; dataSize = (uint32_t)std::min<size_t>(size, d.size() - (pos + 8));
        }
        pos += 8 + size + (size & 1);
    }
    if (!data || channels == 0 || rate == 0) { error = "missing fmt/data chunk: " + path; return false; }
    const int bytes = bits / 8;
    if (!((format == 1 && (bits == 16 || bits == 24 || bits == 32)) || (format == 3 && bits == 32))) {
        error = "unsupported format (need PCM 16/24/32 or float32): " + path; return false;
    }
    const size_t frames = dataSize / (size_t)(bytes * channels);
    out.sampleRate = rate; out.numChannels = channels;
    out.channels.assign(channels, std::vector<float>(frames));
    const uint8_t* p = data;
    for (size_t i = 0; i < frames; ++i) {
        for (int c = 0; c < channels; ++c, p += bytes) {
            float v = 0.0f;
            if (format == 3) { std::memcpy(&v, p, 4); }
            else if (bits == 16) v = (float)(int16_t)detail::rd16(p) / 32768.0f;
            else if (bits == 24) { int32_t x = (p[0] << 8) | (p[1] << 16) | (p[2] << 24); v = (float)(x >> 8) / 8388608.0f; }
            else { v = (float)(int32_t)detail::rd32(p) / 2147483648.0f; }
            out.channels[c][i] = v;
        }
    }
    return true;
}

/// Writes 32-bit float WAV.
inline bool write(const std::string& path, const Audio& a, std::string& error) {
    if (a.channels.empty()) { error = "no channels"; return false; }
    const uint32_t frames = (uint32_t)a.numSamples(), ch = (uint32_t)a.channels.size();
    const uint32_t dataSize = frames * ch * 4;
    std::vector<uint8_t> v; v.reserve(44 + dataSize);
    v.insert(v.end(), {'R','I','F','F'}); detail::wr32(v, 36 + dataSize); v.insert(v.end(), {'W','A','V','E'});
    v.insert(v.end(), {'f','m','t',' '}); detail::wr32(v, 16); detail::wr16(v, 3); detail::wr16(v, (uint16_t)ch);
    detail::wr32(v, (uint32_t)a.sampleRate); detail::wr32(v, (uint32_t)a.sampleRate * ch * 4);
    detail::wr16(v, (uint16_t)(ch * 4)); detail::wr16(v, 32);
    v.insert(v.end(), {'d','a','t','a'}); detail::wr32(v, dataSize);
    for (uint32_t i = 0; i < frames; ++i)
        for (uint32_t c = 0; c < ch; ++c) { float x = a.channels[c][i]; uint32_t u; std::memcpy(&u, &x, 4); detail::wr32(v, u); }
    std::ofstream f(path, std::ios::binary);
    if (!f) { error = "cannot write " + path; return false; }
    f.write((const char*)v.data(), (std::streamsize)v.size());
    return true;
}

} // namespace alignpro::wav
