// Copyright (c) 2026 Muyrec. MIT License.
#include "mio0.h"
#include <cstring>

namespace mio0 {
static uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void wr32(std::vector<uint8_t>& v, size_t o, uint32_t x) { v[o] = x >> 24; v[o + 1] = x >> 16; v[o + 2] = x >> 8; v[o + 3] = x; }

bool decompress(const std::vector<uint8_t>& src, size_t off, std::vector<uint8_t>& out) {
    if (off + 16 > src.size() || memcmp(&src[off], "MIO0", 4)) return false;
    const uint8_t* s = &src[off];
    uint32_t size = rd32(s + 4), comp = rd32(s + 8), unc = rd32(s + 12);
    size_t avail = src.size() - off;
    if (size > 0x1000000 || comp > avail || unc > avail) return false;
    out.clear(); out.reserve(size);
    size_t lay = 16, cp = comp, up = unc; uint32_t layout = 0; int bit = 0;
    while (out.size() < size) {
        if (bit == 0) { if (lay + 4 > avail) return false; layout = rd32(s + lay); lay += 4; bit = 32; }
        bit--;
        if (layout & (1u << bit)) { if (up >= avail) return false; out.push_back(s[up++]); }
        else {
            if (cp + 2 > avail) return false;
            uint16_t v = s[cp] << 8 | s[cp + 1]; cp += 2;
            size_t len = (v >> 12) + 3, dist = (v & 0xFFF) + 1;
            if (dist > out.size()) return false;
            for (size_t i = 0; i < len && out.size() < size; i++) out.push_back(out[out.size() - dist]);
        }
    }
    return true;
}

std::vector<uint8_t> compress(const std::vector<uint8_t>& d) {
    const size_t n = d.size();
    std::vector<uint32_t> layout; std::vector<uint8_t> comp, unc;
    uint32_t cur = 0; int bits = 0;
    auto pushbit = [&](bool b) { cur = (cur << 1) | (b ? 1 : 0); if (++bits == 32) { layout.push_back(cur); cur = 0; bits = 0; } };
    // hash chains over 3-byte prefixes
    const int HB = 15; std::vector<int32_t> head(1 << HB, -1), prev(n, -1);
    auto hash = [&](size_t i) { return ((d[i] << 10) ^ (d[i + 1] << 5) ^ d[i + 2]) & ((1 << HB) - 1); };
    size_t i = 0;
    auto insert = [&](size_t p) { if (p + 2 < n) { int h = hash(p); prev[p] = head[h]; head[h] = (int32_t)p; } };
    while (i < n) {
        size_t bestLen = 0, bestDist = 0;
        if (i + 2 < n) {
            int cand = head[hash(i)]; int chain = 256;
            while (cand >= 0 && chain-- > 0) {
                size_t dist = i - cand;
                if (dist > 4096) break;
                size_t l = 0, maxl = std::min<size_t>(18, n - i);
                while (l < maxl && d[cand + l] == d[i + l]) l++;
                if (l > bestLen) { bestLen = l; bestDist = dist; if (l == 18) break; }
                cand = prev[cand];
            }
        }
        if (bestLen >= 3) {
            pushbit(false);
            uint16_t v = (uint16_t)(((bestLen - 3) << 12) | (bestDist - 1));
            comp.push_back(v >> 8); comp.push_back(v & 0xFF);
            for (size_t k = 0; k < bestLen; k++) insert(i + k);
            i += bestLen;
        } else {
            pushbit(true); unc.push_back(d[i]); insert(i); i++;
        }
    }
    if (bits) { layout.push_back(cur << (32 - bits)); }
    size_t compOff = 16 + layout.size() * 4;
    size_t uncOff = compOff + comp.size();
    std::vector<uint8_t> out(uncOff + unc.size());
    memcpy(&out[0], "MIO0", 4); wr32(out, 4, (uint32_t)n); wr32(out, 8, (uint32_t)compOff); wr32(out, 12, (uint32_t)uncOff);
    for (size_t k = 0; k < layout.size(); k++) wr32(out, 16 + k * 4, layout[k]);
    if (!comp.empty()) memcpy(&out[compOff], comp.data(), comp.size());
    if (!unc.empty()) memcpy(&out[uncOff], unc.data(), unc.size());
    while (out.size() % 16) out.push_back(0);
    return out;
}
}
