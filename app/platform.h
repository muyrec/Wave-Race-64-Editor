// Platform services: picking the ROM and saving the edited ROM.
// Copyright (c) 2026 Muyrec. MIT License.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <functional>

namespace platform {
// Asks the user for a ROM. The callback may run later (Android) or immediately (desktop).
void openRom(std::function<void(std::vector<uint8_t>, std::string name)> done);
// Asks where to save and writes the data. done(ok, message).
void saveRom(const std::vector<uint8_t>& data, const std::string& suggestedName, std::function<void(bool, std::string)> done);
// Runs callbacks queued from other threads (Android activity results). Call once per frame.
void pump();
float uiScale();          // display scaling for touch screens
bool isTouchDevice();
std::string version();
}
