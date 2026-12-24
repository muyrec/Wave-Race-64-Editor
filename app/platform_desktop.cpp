// Desktop (Windows / Linux) platform layer.
// Copyright (c) 2026 Muyrec. MIT License.
#if !defined(__ANDROID__)
#include "platform.h"
#include <SDL.h>
#include <cstdio>
#include <fstream>
#include <iterator>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#endif

namespace platform {
static bool readFile(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}
static std::string baseName(const std::string& p) { size_t s = p.find_last_of("/\\"); return s == std::string::npos ? p : p.substr(s + 1); }

#ifdef _WIN32
static std::wstring widen(const std::string& s) { int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n); w.resize(n ? n - 1 : 0); return w; }
static std::string narrow(const wchar_t* w) { int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr); std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr); s.resize(n ? n - 1 : 0); return s; }
static bool readFileW(const wchar_t* path, std::vector<uint8_t>& out) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz; GetFileSizeEx(h, &sz); out.resize((size_t)sz.QuadPart); DWORD rd = 0;
    BOOL ok = ReadFile(h, out.data(), (DWORD)out.size(), &rd, nullptr); CloseHandle(h);
    return ok && rd == out.size();
}
void openRom(std::function<void(std::vector<uint8_t>, std::string)> done) {
    wchar_t file[1024] = L"";
    OPENFILENAMEW ofn = {}; ofn.lStructSize = sizeof ofn;
    ofn.lpstrFilter = L"N64 ROMs (*.z64;*.n64;*.v64)\0*.z64;*.n64;*.v64\0All files\0*.*\0";
    ofn.lpstrFile = file; ofn.nMaxFile = 1024; ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    ofn.lpstrTitle = L"Open Wave Race 64 ROM";
    if (!GetOpenFileNameW(&ofn)) return;
    std::vector<uint8_t> d;
    if (readFileW(file, d)) done(std::move(d), narrow(file));
}
void saveRom(const std::vector<uint8_t>& data, const std::string& name, std::function<void(bool, std::string)> done) {
    wchar_t file[1024]; wcsncpy(file, widen(name).c_str(), 1023); file[1023] = 0;
    OPENFILENAMEW ofn = {}; ofn.lStructSize = sizeof ofn;
    ofn.lpstrFilter = L"N64 ROM (*.z64)\0*.z64\0"; ofn.lpstrDefExt = L"z64";
    ofn.lpstrFile = file; ofn.nMaxFile = 1024; ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    ofn.lpstrTitle = L"Save edited ROM";
    if (!GetSaveFileNameW(&ofn)) return;
    HANDLE h = CreateFileW(file, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) { done(false, "Could not create the file."); return; }
    DWORD wr = 0; BOOL ok = WriteFile(h, data.data(), (DWORD)data.size(), &wr, nullptr); CloseHandle(h);
    done(ok && wr == data.size(), ok ? "Saved " + narrow(file) : "Write failed.");
}
#else
// Linux build (used for testing): paths come from env vars / arguments.
void openRom(std::function<void(std::vector<uint8_t>, std::string)> done) {
    const char* p = getenv("WR64_ROM");
    std::vector<uint8_t> d;
    if (p && readFile(p, d)) done(std::move(d), p);
}
void saveRom(const std::vector<uint8_t>& data, const std::string& name, std::function<void(bool, std::string)> done) {
    const char* dir = getenv("WR64_OUT"); std::string path = std::string(dir ? dir : ".") + "/" + baseName(name);
    std::ofstream f(path, std::ios::binary); f.write((const char*)data.data(), data.size());
    done((bool)f, "Saved " + path);
}
#endif
void pump() {}
float uiScale() {
    float ddpi = 96;
    if (SDL_GetDisplayDPI(0, &ddpi, nullptr, nullptr) != 0 || ddpi <= 0) ddpi = 96;
    float s = ddpi / 96.0f; return s < 1 ? 1 : s > 3 ? 3 : s;
}
bool isTouchDevice() { return false; }
std::string version() { return "1.4"; }
}
#endif
