// MIO0 compression used by Wave Race 64 assets.
// Copyright (c) 2026 Muyrec. MIT License.
#pragma once
#include <cstdint>
#include <vector>

namespace mio0 {
// Decompresses the MIO0 block at src[off]. Returns false on malformed data.
bool decompress(const std::vector<uint8_t>& src, size_t off, std::vector<uint8_t>& out);
// Compresses data into a MIO0 block (padded to 16 bytes).
std::vector<uint8_t> compress(const std::vector<uint8_t>& data);
}
