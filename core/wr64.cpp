// Copyright (c) 2026 Muyrec. MIT License.
#include "wr64.h"
#include "mio0.h"
#include <cstring>
#include <set>
#include <algorithm>
#include <functional>
#include <cstdio>
#include <cmath>
#include <array>

namespace wr64 {

const char* kCourseNames[NUM_COURSES] = {
    "Dolphin Park", "Sunny Beach", "Sunset Bay", "Marine Fortress", "Drake Lake",
    "Port Blue", "Twilight City", "Southern Island", "Glacier Coast"};

uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
void put32(uint8_t* p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
void put16(uint8_t* p, uint16_t v) { p[0] = v >> 8; p[1] = v & 0xFF; }

// ---- ROM layout constants (USA Rev 1) ----
static const uint32_t MAIN_DELTA = 0x80045800;   // RAM - ROM for the static main segment
static inline uint32_t ram2rom(uint32_t ram) { return ram - MAIN_DELTA; }
static const uint32_t SEG6_RAM = 0x80306800;      // course object data is DMA'd here
static const uint32_t SEG6_MAX = 0x10000;         // buffer size available
static const uint32_t SEG6_ENTRIES = 0x800DC538;  // 11 entries of 0x20 bytes {romStart, romEnd, 6, ...}
static const int SEG6_COUNT = 11;
static const uint32_t SEG6_LIST_A = 0x800DC698;   // course -> entry pointer
static const uint32_t SEG6_LIST_B = 0x800DC6BC;
static const uint32_t GEO_LISTS = 0x800DC4F0;     // 18 pointers to null-terminated groups {start,end,kind,0}
static const uint32_t ROM_DATA_END = 0x7C4C10;    // first free byte after original data

struct TableDef { uint32_t addr; const char* name; bool altBlocks; };
static const TableDef kTables[] = {
    {0x800D6334, "Championship Normal (set 1)", false}, {0x800D635C, "Championship Normal (set 2)", false}, {0x800D6384, "Championship Normal (set 3)", false},
    {0x800D63AC, "Championship Hard (set 1)", false},   {0x800D63D4, "Championship Hard (set 2)", false},   {0x800D63FC, "Championship Hard (set 3)", false},
    {0x800D6424, "Championship Expert (set 1)", false}, {0x800D644C, "Championship Expert (set 2)", false}, {0x800D6474, "Championship Expert (set 3)", false},
    {0x800D649C, "Single race Normal", false}, {0x800D64C4, "Single race Hard", false}, {0x800D64EC, "Single race Expert", false},
    {0x800D6514, "Stunt Mode", false}, {0x800D653C, "Special layout", false},
    {0x800D6564, "Alternate A (set 1)", false}, {0x800D658C, "Alternate A (set 2)", false}, {0x800D65B4, "Alternate A (set 3)", false},
    {0x800D65DC, "Alternate B (set 1)", true},  {0x800D6604, "Alternate B (set 2)", true},  {0x800D662C, "Alternate B (set 3)", true},
};

// object type -> category (from the game's jump tables)
static const int kCat[33] = {0,1,2,3,0,1, 0,1,4, 0,1,4, 0,1,4, 0,1,4, 0,1,4, 0,1,4, 6,7,8,9,10,11,12,13,14};
static const int kVariant[33] = {0,0,0,0,0,0, 1,1,1, 2,2,2, 3,3,3, 4,4,4, 5,5,5, 6,6,6, 1,1,0,0,0,1,1,1,1};

ObjTypeInfo objTypeInfo(int type) {
    static char names[64][48];
    if (type < 0 || type >= NUM_OBJ_TYPES) { snprintf(names[63], 48, "Unknown %d", type); return {names[63], 0xFF00FFFF}; }
    int c = kCat[type];
    const char* base; uint32_t col;
    switch (c) {
        case 0: base = "Red buoy"; col = 0xE83030FF; break;
        case 1: base = "Yellow buoy"; col = 0xF0D020FF; break;
        case 2: base = "Checkpoint"; col = 0x30D0E0FF; break;
        case 3: base = "Start line"; col = 0xFFFFFFFF; break;
        case 4: base = "Route marker"; col = 0x9090A0FF; break;
        default: base = "Stunt object"; col = 0x40E060FF; break;
    }
    if (c >= 6) snprintf(names[type], 48, "%s %d", base, c - 5);
    else if (kVariant[type]) snprintf(names[type], 48, "%s (group %d)", base, kVariant[type]);
    else snprintf(names[type], 48, "%s", base);
    return {names[type], col};
}

bool normalizeRom(std::vector<uint8_t>& rom, std::string& err) {
    if (rom.size() < 0x101000) { err = "File is too small to be an N64 ROM."; return false; }
    uint32_t m = be32(&rom[0]);
    if (m == 0x37804012) { for (size_t i = 0; i + 1 < rom.size(); i += 2) std::swap(rom[i], rom[i + 1]); }
    else if (m == 0x40123780) { for (size_t i = 0; i + 3 < rom.size(); i += 4) { std::swap(rom[i], rom[i + 3]); std::swap(rom[i + 1], rom[i + 2]); } }
    else if (m != 0x80371240) { err = "Not an N64 ROM (unknown header)."; return false; }
    if (memcmp(&rom[0x20], "WAVE RACE 64", 12) || memcmp(&rom[0x3B], "NWRE", 4)) { err = "This is not Wave Race 64 (USA)."; return false; }
    if (rom[0x3F] != 1) { err = "This editor needs Wave Race 64 (USA) version 1.1 (Rev 1). Your ROM is version 1.0."; return false; }
    return true;
}

void fixCrc(std::vector<uint8_t>& rom) {
    uint32_t seed = 0xF8CA4DDC, t1 = seed, t2 = seed, t3 = seed, t4 = seed, t5 = seed, t6 = seed;
    for (uint32_t i = 0x1000; i < 0x101000; i += 4) {
        uint32_t d = be32(&rom[i]);
        uint32_t r = t6 + d; if (r < t6) t4++;
        t6 = r; t3 ^= d;
        uint32_t s = d & 0x1F; uint32_t r2 = s ? ((d << s) | (d >> (32 - s))) : d;
        t5 += r2;
        if (t2 > d) t2 ^= r2; else t2 ^= t6 ^ d;
        t1 += t5 ^ d;
    }
    put32(&rom[0x10], t6 ^ t4 ^ t3);
    put32(&rom[0x14], t5 ^ t2 ^ t1);
}

static bool readList(const std::vector<uint8_t>& rom, uint32_t romOff, size_t limit, std::vector<Obj>& out) {
    out.clear();
    for (size_t o = romOff; o + 16 <= limit; o += 8) {
        Obj ob; ob.x = (int16_t)be16(&rom[o]); ob.z = (int16_t)be16(&rom[o + 2]); ob.type = (int16_t)be16(&rom[o + 4]); ob.angle = (int16_t)be16(&rom[o + 6]);
        if (ob.angle == -1 && ob.x == -1 && ob.z == -1 && ob.type == -1) return true;  // empty list
        out.push_back(ob);
        if ((int16_t)be16(&rom[o + 14]) == -1) return true;
        if (out.size() > 2000) return false;
    }
    return false;
}

bool Project::load(const std::vector<uint8_t>& romBytes, std::string& err) {
    rom = romBytes;
    if (!normalizeRom(rom, err)) return false;
    lists.clear();
    for (auto& c : courses) c = Course();
    for (int c = 0; c < NUM_COURSES; c++) courses[c].id = c;
    std::map<std::pair<int, uint32_t>, int> seen;  // (block, addr) -> list index
    for (const TableDef& t : kTables) {
        for (int c = 0; c < NUM_COURSES; c++) {
            uint32_t slot = ram2rom(t.addr + 4 * c);
            uint32_t p = be32(&rom[slot]);
            if (!p) continue;
            int block; uint32_t romOff, limit;
            if (p >= SEG6_RAM && p < SEG6_RAM + SEG6_MAX) {
                uint32_t entPtr = be32(&rom[ram2rom((t.altBlocks ? SEG6_LIST_B : SEG6_LIST_A) + 4 * c)]);
                block = (entPtr - SEG6_ENTRIES) / 0x20;
                if (block < 0 || block >= SEG6_COUNT) continue;
                uint32_t e = ram2rom(SEG6_ENTRIES + 0x20 * block);
                uint32_t bs = be32(&rom[e]), bend = be32(&rom[e + 4]);
                romOff = bs + (p - SEG6_RAM); limit = bend;
                if (romOff >= limit || bend > rom.size()) continue;
            } else if (p >= 0x80046850 && p < 0x800F0000) {
                block = -1; romOff = ram2rom(p); limit = (uint32_t)rom.size();
            } else continue;
            auto key = std::make_pair(block, p);
            auto it = seen.find(key);
            int li;
            if (it == seen.end()) {
                ObjList L; L.course = c; L.block = block; L.origAddr = p;
                if (!readList(rom, romOff, limit, L.objs)) continue;
                L.origCount = L.objs.size();
                li = (int)lists.size(); lists.push_back(L); seen[key] = li;
                courses[c].lists.push_back(li);
            } else li = it->second;
            lists[li].slots.push_back(slot);
            lists[li].usedBy.push_back(t.name);
        }
    }
    loadCollision();
    loadWaves();
    return true;
}

bool Project::anyDirty() const {
    for (auto& l : lists) if (l.dirty) return true;
    for (auto& c : courses) if (c.geo1p.dirty || c.geo2p.dirty) return true;
    for (auto& k : colls) if (k.dirty) return true;
    if (waves.dirty) return true;
    return false;
}

// ---------------- geometry ----------------
void Geometry::setVertex(uint32_t idx, int16_t x, int16_t y, int16_t z) {
    GeoVtx& v = verts[idx]; v.x = x; v.y = y; v.z = z;
    put16(&seg[v.off], x); put16(&seg[v.off + 2], y); put16(&seg[v.off + 4], z);
    dirty = true;
}
void Geometry::setVertexColor(uint32_t idx, uint8_t r, uint8_t g, uint8_t b) {
    GeoVtx& v = verts[idx]; v.r = r; v.g = g; v.b = b;
    seg[v.off + 12] = r; seg[v.off + 13] = g; seg[v.off + 14] = b;
    dirty = true;
}

static void decodeTexture(Texture& t, const uint8_t* src, size_t avail, int fmt, int siz, int w, int h, const uint8_t* tlut, size_t tlutAvail, int pal) {
    t.w = w; t.h = h; t.rgba.assign((size_t)w * h * 4, 255);
    auto r5 = [](uint16_t c, uint8_t* o) { o[0] = ((c >> 11) & 31) * 255 / 31; o[1] = ((c >> 6) & 31) * 255 / 31; o[2] = ((c >> 1) & 31) * 255 / 31; o[3] = (c & 1) ? 255 : 0; };
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        size_t i = (size_t)y * w + x; uint8_t* o = &t.rgba[i * 4];
        size_t bitpos = i * (4u << siz);  // siz: 0=4b 1=8b 2=16b 3=32b
        size_t bo = bitpos / 8;
        if (bo + (siz == 3 ? 4 : siz == 2 ? 2 : 1) > avail) { o[0] = o[1] = o[2] = 128; continue; }
        if (fmt == 0 && siz == 2) r5(be16(src + bo), o);
        else if (fmt == 0 && siz == 3) { memcpy(o, src + bo, 4); }
        else if (fmt == 3 && siz == 2) { o[0] = o[1] = o[2] = src[bo]; o[3] = src[bo + 1]; }
        else if (fmt == 3 && siz == 1) { uint8_t v = src[bo]; o[0] = o[1] = o[2] = (v >> 4) * 17; o[3] = (v & 15) * 17; }
        else if (fmt == 3 && siz == 0) { uint8_t v = (src[bo] >> ((i & 1) ? 0 : 4)) & 15; o[0] = o[1] = o[2] = (v >> 1) * 255 / 7; o[3] = (v & 1) ? 255 : 0; }
        else if (fmt == 4 && siz == 1) { o[0] = o[1] = o[2] = o[3] = src[bo]; }
        else if (fmt == 4 && siz == 0) { uint8_t v = (src[bo] >> ((i & 1) ? 0 : 4)) & 15; o[0] = o[1] = o[2] = o[3] = v * 17; }
        else if (fmt == 2) {
            int idx = siz == 0 ? ((src[bo] >> ((i & 1) ? 0 : 4)) & 15) + pal * 16 : src[bo];
            if (tlut && (size_t)idx * 2 + 2 <= tlutAvail) r5(be16(tlut + idx * 2), o); else { o[0] = o[1] = o[2] = idx; }
        } else { o[0] = 200; o[1] = 0; o[2] = 200; }
    }
}

bool Project::decodeGeometry(Geometry& g, int geoIndex) {
    g = Geometry(); g.geoIndex = geoIndex;
    uint32_t grp = be32(&rom[ram2rom(GEO_LISTS + 4 * geoIndex)]);
    for (uint32_t e = ram2rom(grp); e + 16 <= rom.size(); e += 16) {
        uint32_t s = be32(&rom[e]), en = be32(&rom[e + 4]), kind = be32(&rom[e + 8]);
        if (!s) break;
        if (kind == 5 && !g.romStart) { g.romStart = s; g.romEnd = en; }
        else if (kind == 8 && !g.texRomStart) { g.texRomStart = s; g.texRomEnd = en; }
    }
    if (!g.romStart || !mio0::decompress(rom, g.romStart, g.seg)) return false;
    g.origSeg = g.seg;
    if (g.texRomStart) mio0::decompress(rom, g.texRomStart, g.texSeg);
    const std::vector<uint8_t>& S = g.seg;
    auto segPtr = [&](uint32_t a, size_t& avail) -> const uint8_t* {
        uint32_t sg = a >> 24, o = a & 0xFFFFFF;
        const std::vector<uint8_t>* v = sg == 0x0D ? &g.seg : sg == 0x0E ? &g.texSeg : nullptr;
        if (!v || o >= v->size()) { avail = 0; return nullptr; }
        avail = v->size() - o; return v->data() + o;
    };
    // collect display list roots: every target of a G_DL (0x06) to segment D, plus every
    // D-address from the per-course root tables.
    std::set<uint32_t> roots;
    for (size_t a = 0; a + 8 <= S.size(); a += 8) {
        if (S[a] == 0x06 && S[a + 4] == 0x0D) { uint32_t t = be32(&S[a + 4]) & 0xFFFFFF; if (t < S.size() && !(t & 7)) roots.insert(t); }
    }
    for (uint32_t tab = 0x800D5470; tab <= 0x800D5680; tab += 0x30)
        for (int c = 0; c < 12; c++) { uint32_t p = be32(&rom[ram2rom(tab + 4 * c)]); if ((p >> 24) == 0x0D && (p & 0xFFFFFF) < S.size()) roots.insert(p & 0xFFFFFF); }
    std::set<uint32_t> called;
    for (size_t a = 0; a + 8 <= S.size(); a += 8) if (S[a] == 0x06 && S[a + 4] == 0x0D) called.insert(be32(&S[a + 4]) & 0xFFFFFF);
    std::set<uint32_t> visited;
    std::map<std::string, int> texCache;
    // RDP state
    struct Tile { int fmt = 0, siz = 0, line = 0, tmem = 0, pal = 0, cms = 0, cmt = 0, ms = 0, mt = 0; int uls = 0, ult = 0, lrs = 0, lrt = 0; };
    struct St { uint32_t vbuf[64]; int nv = 0; uint32_t geom = 0; uint32_t timg = 0; int timgW = 0; std::map<int, uint32_t> tmemSrc; uint32_t tlut = 0; Tile tiles[8]; bool texOn = false; float sS = 1, sT = 1; } st;
    std::function<void(uint32_t, int)> walk = [&](uint32_t off, int depth) {
        if (depth > 12) return;
        for (int guard = 0; off + 8 <= S.size() && guard < 20000; off += 8, guard++) {
            uint32_t w0 = be32(&S[off]), w1 = be32(&S[off + 4]);
            uint8_t op = w0 >> 24;
            switch (op) {
                case 0x04: {  // G_VTX (Wave Race variant)
                    uint32_t len = (w0 & 0xFFFF) + 1;
                    if (len % 0x210 || (w1 >> 24) != 0x0D) return;
                    int n = len / 0x210; int v0 = ((w0 >> 16) & 0xFF) / 5;
                    uint32_t src = w1 & 0xFFFFFF;
                    for (int i = 0; i < n && v0 + i < 64; i++) {
                        uint32_t vo = src + 16 * i;
                        if (vo + 16 > S.size()) break;
                        auto it = g.vIndex.find(vo);
                        if (it == g.vIndex.end()) {
                            GeoVtx v; v.off = vo; v.x = be16(&S[vo]); v.y = be16(&S[vo + 2]); v.z = be16(&S[vo + 4]);
                            v.s = be16(&S[vo + 8]); v.t = be16(&S[vo + 10]); v.r = S[vo + 12]; v.g = S[vo + 13]; v.b = S[vo + 14]; v.a = S[vo + 15];
                            g.vIndex[vo] = (uint32_t)g.verts.size(); g.verts.push_back(v);
                            st.vbuf[v0 + i] = (uint32_t)g.verts.size() - 1;
                        } else st.vbuf[v0 + i] = it->second;
                    }
                    st.nv = std::max(st.nv, v0 + n);
                    break;
                }
                case 0xB5:    // G_QUAD: v0..v3 in w1, indices * 5
                case 0xBF: {  // G_TRI1, indices * 5
                  int nq = op == 0xB5 ? 2 : 1;
                  for (int q = 0; q < nq; q++) {
                    int ia, ib, ic;
                    if (op == 0xBF) { ia = ((w1 >> 16) & 0xFF) / 5; ib = ((w1 >> 8) & 0xFF) / 5; ic = (w1 & 0xFF) / 5; }
                    else { int a0 = (w1 >> 24) / 5, a1 = ((w1 >> 16) & 0xFF) / 5, a2 = ((w1 >> 8) & 0xFF) / 5, a3 = (w1 & 0xFF) / 5;
                           ia = a0; ib = q ? a2 : a1; ic = q ? a3 : a2; }
                    if (ia >= st.nv || ib >= st.nv || ic >= st.nv) continue;
                    GeoTri t; t.v[0] = st.vbuf[ia]; t.v[1] = st.vbuf[ib]; t.v[2] = st.vbuf[ic];
                    t.lit = (st.geom & 0x20000) != 0; t.tex = -1; t.su = t.sv = 1; t.ou = t.ov = 0;
                    if (st.texOn) {
                        Tile& tl = st.tiles[0];
                        int w = (tl.lrs - tl.uls) / 4 + 1, h = (tl.lrt - tl.ult) / 4 + 1;
                        auto it = st.tmemSrc.find(tl.tmem);
                        if (it != st.tmemSrc.end() && w > 0 && h > 0 && w <= 256 && h <= 256) {
                            char key[96]; snprintf(key, sizeof key, "%08x-%d-%d-%d-%d-%08x-%d-%d%d", it->second, tl.fmt, tl.siz, w, h, st.tlut, tl.pal, tl.cms, tl.cmt);
                            auto tc = texCache.find(key);
                            if (tc == texCache.end()) {
                                size_t av = 0, tav = 0; const uint8_t* p = segPtr(it->second, av); const uint8_t* tp = st.tlut ? segPtr(st.tlut, tav) : nullptr;
                                int idx = -1;
                                if (p) {
                                    Texture tx; decodeTexture(tx, p, av, tl.fmt, tl.siz, w, h, tp, tav, tl.pal);
                                    tx.mirrorS = tl.cms & 1; tx.mirrorT = tl.cmt & 1; tx.clampS = (tl.cms & 2) || !tl.ms; tx.clampT = (tl.cmt & 2) || !tl.mt;
                                    idx = (int)g.textures.size(); g.textures.push_back(std::move(tx));
                                }
                                tc = texCache.emplace(key, idx).first;
                            }
                            t.tex = tc->second;
                            if (t.tex >= 0) { t.su = st.sS / (32.0f * w); t.sv = st.sT / (32.0f * h); t.ou = -tl.uls / 4.0f / w; t.ov = -tl.ult / 4.0f / h; }
                        }
                    }
                    g.tris.push_back(t);
                  }
                  break;
                }
                case 0x06: {
                    uint32_t t = w1 & 0xFFFFFF;
                    if ((w1 >> 24) == 0x0D && t < S.size()) {
                        if ((w0 >> 16) & 0xFF) { off = t - 8; continue; }  // branch
                        walk(t, depth + 1);
                    }
                    break;
                }
                case 0xB8: return;
                case 0xB6: st.geom &= ~w1; break;
                case 0xB7: st.geom |= w1; break;
                case 0xBB: st.texOn = (w0 & 0xFF) != 0; st.sS = (w1 >> 16) / 65536.0f; st.sT = (w1 & 0xFFFF) / 65536.0f; if (st.sS == 0) st.sS = 1; if (st.sT == 0) st.sT = 1; break;
                case 0xFD: st.timg = w1; st.timgW = (w0 & 0xFFF) + 1; break;
                case 0xF5: { int ti = (w1 >> 24) & 7; Tile& tl = st.tiles[ti]; tl.fmt = (w0 >> 21) & 7; tl.siz = (w0 >> 19) & 3; tl.line = (w0 >> 9) & 0x1FF; tl.tmem = w0 & 0x1FF; tl.pal = (w1 >> 20) & 15; tl.cmt = (w1 >> 18) & 3; tl.mt = (w1 >> 14) & 15; tl.cms = (w1 >> 8) & 3; tl.ms = (w1 >> 4) & 15; break; }
                case 0xF2: { int ti = (w1 >> 24) & 7; Tile& tl = st.tiles[ti]; tl.uls = (w0 >> 12) & 0xFFF; tl.ult = w0 & 0xFFF; tl.lrs = (w1 >> 12) & 0xFFF; tl.lrt = w1 & 0xFFF; break; }
                case 0xF3: case 0xF4: { int ti = (w1 >> 24) & 7; st.tmemSrc[st.tiles[ti].tmem] = st.timg; break; }
                case 0xF0: st.tlut = st.timg; break;
                default: break;
            }
        }
    };
    // walk top-level roots first (lists never called by others), then the rest
    for (uint32_t r : roots) if (!called.count(r)) { st = St(); walk(r, 0); }
    (void)visited;
    return true;
}

bool Project::loadGeometry(int c) {
    Course& C = courses[c];
    if (C.geoLoaded) return true;
    bool a = decodeGeometry(C.geo1p, c);
    bool b = c > 0 ? decodeGeometry(C.geo2p, 9 + c) : false;
    C.geoLoaded = true;
    return a || b;
}


// ---------------- collision ----------------
static const uint32_t T2D_MAIN[4] = {0x800D699C, 0x800D69CC, 0x800D69FC, 0x800D6A2C};
static const uint32_t T2D_ALT[4]  = {0x800D6A5C, 0x800D6A8C, 0x800D6ABC, 0x800D6AEC};
static const uint32_t T3D_MAIN[4] = {0x800D6B1C, 0x800D6B4C, 0x800D6B7C, 0x800D6BAC};
static const uint32_t T3D_ALT[4]  = {0x800D6BDC, 0x800D6C0C, 0x800D6C3C, 0x800D6C6C};

static float bef(const uint8_t* p) { uint32_t u = be32(p); float f; memcpy(&f, &u, 4); return f; }
static void putf(uint8_t* p, float f) { uint32_t u; memcpy(&u, &f, 4); put32(p, u); }
static int32_t bei(const uint8_t* p) { return (int32_t)be32(p); }

static GridDesc read3D(const uint8_t* d) {
    GridDesc g; g.minX = bei(d); g.minZ = bei(d + 4); g.rangeX = bei(d + 16); g.rangeZ = bei(d + 20); g.cellsX = bei(d + 24); g.cellsZ = bei(d + 28);
    g.bitsX = bei(d + 32); g.bitsZ = bei(d + 36); g.shiftX = bei(d + 48); g.shiftZ = bei(d + 52); g.flag = (int16_t)be16(d + 56); return g;
}
static void write3D(uint8_t* d, const GridDesc& g) {
    put32(d, g.minX); put32(d + 4, g.minZ); put32(d + 8, g.minX + g.rangeX); put32(d + 12, g.minZ + g.rangeZ); put32(d + 16, g.rangeX); put32(d + 20, g.rangeZ);
    put32(d + 24, g.cellsX); put32(d + 28, g.cellsZ); put32(d + 32, g.bitsX); put32(d + 36, g.bitsZ); put32(d + 40, 1 << g.shiftX); put32(d + 44, 1 << g.shiftZ);
    put32(d + 48, g.shiftX); put32(d + 52, g.shiftZ); put16(d + 56, (uint16_t)g.flag);
}
static GridDesc read2D(const uint8_t* d, float& h) {
    GridDesc g; g.minX = bei(d); g.rangeX = bei(d + 8); g.minZ = bei(d + 12); g.rangeZ = bei(d + 20); g.cellsX = bei(d + 24); g.bitsX = bei(d + 28);
    g.cellsZ = bei(d + 32); g.bitsZ = bei(d + 36); g.shiftX = bei(d + 44); g.shiftZ = bei(d + 52); h = bef(d + 56); g.flag = bei(d + 60); return g;
}
static void write2D(uint8_t* d, const GridDesc& g, float h) {
    put32(d, g.minX); put32(d + 4, g.minX + g.rangeX); put32(d + 8, g.rangeX); put32(d + 12, g.minZ); put32(d + 16, g.minZ + g.rangeZ); put32(d + 20, g.rangeZ);
    put32(d + 24, g.cellsX); put32(d + 28, g.bitsX); put32(d + 32, g.cellsZ); put32(d + 36, g.bitsZ); put32(d + 40, 1 << g.shiftX); put32(d + 44, g.shiftX);
    put32(d + 48, 1 << g.shiftZ); put32(d + 52, g.shiftZ); putf(d + 56, h); put32(d + 60, g.flag);
}
static uint32_t cellCount(const GridDesc& g) { return g.flag ? (uint32_t)g.cellsX << g.bitsZ : (uint32_t)g.cellsZ << g.bitsX; }
static uint32_t cellIndex(const GridDesc& g, int cx, int cz) { return g.flag ? ((uint32_t)cx << g.bitsZ) | cz : ((uint32_t)cz << g.bitsX) | cx; }

// Solve a 3x3 system (rows m) for x.
static bool solve3(const double m[3][3], const double r[3], double x[3]) {
    double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    if (fabs(det) < 1e-12) return false;
    for (int c = 0; c < 3; c++) {
        double mm[3][3]; memcpy(mm, m, sizeof mm);
        for (int k = 0; k < 3; k++) mm[k][c] = r[k];
        x[c] = (mm[0][0] * (mm[1][1] * mm[2][2] - mm[1][2] * mm[2][1]) - mm[0][1] * (mm[1][0] * mm[2][2] - mm[1][2] * mm[2][0]) + mm[0][2] * (mm[1][0] * mm[2][1] - mm[1][1] * mm[2][0])) / det;
    }
    return true;
}
// Game record: A, N, E1 (edge AB), E2 (edge AC), E3 (toward BC), limit
bool collTriFromRecord(const uint8_t* p, CollTri& t) {
    double f[16]; for (int k = 0; k < 16; k++) f[k] = bef(p + 4 * k);
    const double *A = f, *N = f + 3, *E1 = f + 6, *E2 = f + 9, *E3 = f + 12; double L = f[15];
    double nA = N[0] * A[0] + N[1] * A[1] + N[2] * A[2], e3A = E3[0] * A[0] + E3[1] * A[1] + E3[2] * A[2] - L;
    double m1[3][3] = {{N[0], N[1], N[2]}, {E1[0], E1[1], E1[2]}, {E3[0], E3[1], E3[2]}}, r1[3] = {nA, E1[0] * A[0] + E1[1] * A[1] + E1[2] * A[2], e3A};
    double m2[3][3] = {{N[0], N[1], N[2]}, {E2[0], E2[1], E2[2]}, {E3[0], E3[1], E3[2]}}, r2[3] = {nA, E2[0] * A[0] + E2[1] * A[1] + E2[2] * A[2], e3A};
    double B[3], C[3];
    if (!solve3(m1, r1, B) || !solve3(m2, r2, C)) return false;
    for (int k = 0; k < 3; k++) { t.v[0][k] = (float)A[k]; t.v[1][k] = (float)B[k]; t.v[2][k] = (float)C[k]; }
    return true;
}
void collTriToRecord(const CollTri& t, uint8_t* p) {
    auto sub = [](const float* a, const float* b, double* o) { for (int k = 0; k < 3; k++) o[k] = (double)a[k] - b[k]; };
    auto crossd = [](const double* a, const double* b, double* o) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; };
    auto nrm = [](double* a) { double l = sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); if (l > 0) for (int k = 0; k < 3; k++) a[k] /= l; };
    double AB[3], AC[3], BC[3], N[3], E1[3], E2[3], E3[3], BA[3];
    sub(t.v[1], t.v[0], AB); sub(t.v[2], t.v[0], AC); sub(t.v[2], t.v[1], BC); sub(t.v[0], t.v[1], BA);
    crossd(AB, AC, N); nrm(N);
    crossd(AB, N, E1); nrm(E1);
    crossd(N, AC, E2); nrm(E2);
    crossd(BC, N, E3); nrm(E3);
    double L = E3[0] * BA[0] + E3[1] * BA[1] + E3[2] * BA[2];
    double out[16] = {t.v[0][0], t.v[0][1], t.v[0][2], N[0], N[1], N[2], E1[0], E1[1], E1[2], E2[0], E2[1], E2[2], E3[0], E3[1], E3[2], L};
    for (int k = 0; k < 16; k++) putf(p + 4 * k, (float)out[k]);
}
static void wallToRecord(const CollWall& w, uint8_t* p) {
    double dx = w.x1 - w.x0, dz = w.z1 - w.z0, len = sqrt(dx * dx + dz * dz);
    if (len > 0) { dx /= len; dz /= len; }
    float f[8] = {w.x0, w.z0, (float)-dz, (float)dx, (float)dx, (float)dz, (float)len, 0};
    for (int k = 0; k < 8; k++) putf(p + 4 * k, f[k]);
}

void Project::loadCollision() {
    colls.clear();
    std::map<int, int> byBlock;
    for (int c = 0; c < NUM_COURSES; c++) {
        for (int alt = 0; alt < 2; alt++) {
            uint32_t entPtr = be32(&rom[ram2rom((alt ? SEG6_LIST_B : SEG6_LIST_A) + 4 * c)]);
            int block = (int)(entPtr - SEG6_ENTRIES) / 0x20;
            if (block < 0 || block >= SEG6_COUNT) continue;
            uint32_t e = ram2rom(SEG6_ENTRIES + 0x20 * block);
            uint32_t bs = be32(&rom[e]), bend = be32(&rom[e + 4]);
            const uint32_t* t3 = alt ? T3D_ALT : T3D_MAIN; const uint32_t* t2 = alt ? T2D_ALT : T2D_MAIN;
            uint32_t p3[4], p2[4]; bool ok3 = true, ok2 = true;
            for (int k = 0; k < 4; k++) {
                p3[k] = be32(&rom[ram2rom(t3[k] + 4 * c)]); p2[k] = be32(&rom[ram2rom(t2[k] + 4 * c)]);
                if (p3[k] < SEG6_RAM || p3[k] >= SEG6_RAM + (bend - bs)) ok3 = false;
                if (p2[k] < SEG6_RAM || p2[k] >= SEG6_RAM + (bend - bs)) ok2 = false;
            }
            int ci;
            auto it = byBlock.find(block);
            if (it != byBlock.end()) ci = it->second;
            else {
                Collision C; C.course = c; C.block = block;
                C.label = (c == 2 || c == 5) ? (alt ? "Alternate course data" : "Main course data") : "Course";
                const uint8_t* B = &rom[bs];
                auto at = [&](uint32_t ram) { return B + (ram - SEG6_RAM); };
                uint32_t blen = bend - bs;
                if (ok3) {
                    C.has3 = true; for (int k = 0; k < 4; k++) C.a3[k] = p3[k];
                    C.g3 = read3D(at(p3[0])); C.cells3 = cellCount(C.g3);
                    bool active3 = C.g3.rangeX > 0 && C.g3.rangeZ > 0;
                    if (!active3) { C.cells3 = 0; }
                    const uint8_t* cells = at(p3[3]); const uint8_t* lists = at(p3[2]);
                    uint32_t maxIdx = 0, maxEnd = 0;
                    for (uint32_t i = 0; i < C.cells3 && (p3[3] - SEG6_RAM) + 2 * i + 2 <= blen; i++) {
                        uint32_t o = 2 * be16(cells + 2 * i);
                        while ((p3[2] - SEG6_RAM) + o + 2 <= blen) { uint16_t v = be16(lists + o); o += 2; if (!v) break; maxIdx = std::max<uint32_t>(maxIdx, v); }
                        maxEnd = std::max(maxEnd, o);
                    }
                    C.cap3Lists = active3 ? maxEnd : 0;
                    if (!active3) maxIdx = 0;
                    for (uint32_t i = 0; i < maxIdx && (p3[1] - SEG6_RAM) + 64 * (i + 1) <= blen; i++) { CollTri t; if (collTriFromRecord(at(p3[1]) + 64 * i, t)) C.tris.push_back(t); else { t = CollTri(); C.tris.push_back(t); } }
                    C.origTris = C.tris.size();
                    for (auto& t : C.tris) for (int v = 0; v < 3; v++) { C.ext3[0] = std::min(C.ext3[0], t.v[v][0]); C.ext3[1] = std::min(C.ext3[1], t.v[v][2]); C.ext3[2] = std::max(C.ext3[2], t.v[v][0]); C.ext3[3] = std::max(C.ext3[3], t.v[v][2]); }
                }
                if (ok2) {
                    C.has2 = true; for (int k = 0; k < 4; k++) C.a2[k] = p2[k];
                    C.g2 = read2D(at(p2[0]), C.wallHeight); C.cells2 = cellCount(C.g2);
                    bool active2 = C.g2.rangeX > 0 && C.g2.rangeZ > 0;
                    if (!active2) C.cells2 = 0;
                    const uint8_t* cells = at(p2[3]); const uint8_t* lists = at(p2[2]);
                    uint32_t maxIdx = 0, maxEnd = 0;
                    for (uint32_t i = 0; i < C.cells2 && (p2[3] - SEG6_RAM) + 2 * i + 2 <= blen; i++) {
                        int32_t o = (int16_t)be16(cells + 2 * i);
                        if (o < 0) continue;
                        while ((p2[2] - SEG6_RAM) + o + 1 <= blen) { uint8_t v = lists[o++]; if (!v) break; maxIdx = std::max<uint32_t>(maxIdx, v); }
                        maxEnd = std::max<uint32_t>(maxEnd, o);
                    }
                    C.cap2Lists = active2 ? maxEnd : 0;
                    if (!active2) maxIdx = 0;
                    for (uint32_t i = 1; i <= maxIdx; i++) {
                        const uint8_t* r = at(p2[1]) + 32 * i;
                        float x0 = bef(r), z0 = bef(r + 4), dx = bef(r + 16), dz = bef(r + 20), len = bef(r + 24);
                        C.walls.push_back({x0, z0, x0 + dx * len, z0 + dz * len});
                    }
                    C.origWalls = C.walls.size();
                    for (auto& w : C.walls) { C.ext2[0] = std::min({C.ext2[0], w.x0, w.x1}); C.ext2[1] = std::min({C.ext2[1], w.z0, w.z1}); C.ext2[2] = std::max({C.ext2[2], w.x0, w.x1}); C.ext2[3] = std::max({C.ext2[3], w.z0, w.z1}); }
                }
                ci = (int)colls.size(); colls.push_back(C); byBlock[block] = ci;
                courses[c].colls.push_back(ci);
            }
            Collision& C = colls[ci];
            for (int k = 0; k < 4; k++) {
                if (ok3 && p3[k] == C.a3[k]) C.slots3[k].push_back(ram2rom(t3[k] + 4 * c));
                if (ok2 && p2[k] == C.a2[k]) C.slots2[k].push_back(ram2rom(t2[k] + 4 * c));
            }
        }
    }
}

// Grows a grid (by whole cells, keeping its origin) when edited data reaches past both the grid and the
// original data's own extent on that side. Unedited data never changes the grid.
static void fitGrid(GridDesc& g, float mnx, float mnz, float mxx, float mxz, const float* ext) {
    if (g.rangeX <= 0 || g.rangeZ <= 0) {  // grid was switched off in the original data: start a fresh one
        if (g.shiftX < 7 || g.shiftX > 11) g.shiftX = 8;
        if (g.shiftZ < 7 || g.shiftZ > 11) g.shiftZ = 8;
        int sx = 1 << g.shiftX, sz = 1 << g.shiftZ;
        g.minX = (int)floorf((mnx - 64) / sx) * sx; g.minZ = (int)floorf((mnz - 64) / sz) * sz;
        g.cellsX = std::max(1, (int)ceilf((mxx + 64 - g.minX) / sx)); g.cellsZ = std::max(1, (int)ceilf((mxz + 64 - g.minZ) / sz));
    } else {
        int sx = 1 << g.shiftX, sz = 1 << g.shiftZ;
        float lo_x = std::min((float)g.minX, ext[0]), lo_z = std::min((float)g.minZ, ext[1]);
        float hi_x = std::max((float)(g.minX + g.rangeX), ext[2]), hi_z = std::max((float)(g.minZ + g.rangeZ), ext[3]);
        int addL = mnx < lo_x ? (int)ceilf((g.minX - (mnx - 64)) / sx) : 0;
        int addB = mnz < lo_z ? (int)ceilf((g.minZ - (mnz - 64)) / sz) : 0;
        int addR = mxx > hi_x ? (int)ceilf(((mxx + 64) - (g.minX + g.rangeX)) / sx) : 0;
        int addT = mxz > hi_z ? (int)ceilf(((mxz + 64) - (g.minZ + g.rangeZ)) / sz) : 0;
        if (!addL && !addB && !addR && !addT) return;
        g.minX -= addL * sx; g.minZ -= addB * sz;
        g.cellsX = g.rangeX / sx + addL + addR; g.cellsZ = g.rangeZ / sz + addB + addT;
    }
    int sx = 1 << g.shiftX, sz = 1 << g.shiftZ;
    g.rangeX = g.cellsX * sx; g.rangeZ = g.cellsZ * sz;
    g.bitsX = 0; while ((1 << g.bitsX) < g.cellsX) g.bitsX++;
    g.bitsZ = 0; while ((1 << g.bitsZ) < g.cellsZ) g.bitsZ++;
}
// 2D separating-axis test: convex polygon (2 or 3 points, XZ) vs axis-aligned rectangle.
static bool polyOverlapsRect(const float (*pt)[2], int n, float rx0, float rz0, float rx1, float rz1) {
    float mnx = 1e30f, mxx = -1e30f, mnz = 1e30f, mxz = -1e30f;
    for (int i = 0; i < n; i++) { mnx = std::min(mnx, pt[i][0]); mxx = std::max(mxx, pt[i][0]); mnz = std::min(mnz, pt[i][1]); mxz = std::max(mxz, pt[i][1]); }
    if (mxx < rx0 || mnx > rx1 || mxz < rz0 || mnz > rz1) return false;
    float corners[4][2] = {{rx0, rz0}, {rx1, rz0}, {rx1, rz1}, {rx0, rz1}};
    for (int i = 0; i < n; i++) {
        const float* a = pt[i]; const float* b = pt[(i + 1) % n];
        float ax = -(b[1] - a[1]), az = b[0] - a[0];
        if (ax == 0 && az == 0) continue;
        float pmin = 1e30f, pmax = -1e30f, rmin = 1e30f, rmax = -1e30f;
        for (int k = 0; k < n; k++) { float d = pt[k][0] * ax + pt[k][1] * az; pmin = std::min(pmin, d); pmax = std::max(pmax, d); }
        for (auto& c : corners) { float d = c[0] * ax + c[1] * az; rmin = std::min(rmin, d); rmax = std::max(rmax, d); }
        if (pmax < rmin || pmin > rmax) return false;
    }
    return true;
}
// Builds per-cell index lists (1-based item numbers), the way the game's own data is laid out:
// an item is listed in every cell within m units of its footprint (m covers the game's push-out distance).
static std::vector<std::vector<uint16_t>> buildCells(const GridDesc& g, const std::vector<std::array<float, 6>>& items, int npts, float m) {
    std::vector<std::vector<uint16_t>> cells(cellCount(g));
    int sx = 1 << g.shiftX, sz = 1 << g.shiftZ;
    for (size_t i = 0; i < items.size(); i++) {
        float pt[3][2] = {{items[i][0], items[i][1]}, {items[i][2], items[i][3]}, {items[i][4], items[i][5]}};
        float mnx = 1e30f, mxx = -1e30f, mnz = 1e30f, mxz = -1e30f;
        for (int k = 0; k < npts; k++) { mnx = std::min(mnx, pt[k][0]); mxx = std::max(mxx, pt[k][0]); mnz = std::min(mnz, pt[k][1]); mxz = std::max(mxz, pt[k][1]); }
        int x0 = std::max(0, (int)floorf(mnx - m - g.minX) >> g.shiftX), x1 = std::min(g.cellsX - 1, (int)floorf(mxx + m - g.minX) >> g.shiftX);
        int z0 = std::max(0, (int)floorf(mnz - m - g.minZ) >> g.shiftZ), z1 = std::min(g.cellsZ - 1, (int)floorf(mxz + m - g.minZ) >> g.shiftZ);
        for (int cz = z0; cz <= z1; cz++) for (int cx = x0; cx <= x1; cx++) {
            float rx0 = g.minX + cx * sx - m, rz0 = g.minZ + cz * sz - m, rx1 = g.minX + (cx + 1) * sx + m, rz1 = g.minZ + (cz + 1) * sz + m;
            if (polyOverlapsRect(pt, npts, rx0, rz0, rx1, rz1)) cells[cellIndex(g, cx, cz)].push_back((uint16_t)(i + 1));
        }
    }
    return cells;
}


// Packs cell lists the way the game does: sorted entries, 0-terminated, and a list that is the tail of an
// already stored list points into it. Returns offsets in entries; out gets the entries (with terminators).
static std::vector<uint32_t> packLists(std::vector<std::vector<uint16_t>>& cl, std::vector<uint16_t>& out) {
    std::vector<uint32_t> off(cl.size(), 0);
    out.assign(1, 0);  // entry 0 is a shared empty list
    std::map<std::vector<uint16_t>, uint32_t> suffix;
    std::vector<size_t> order;
    for (size_t i = 0; i < cl.size(); i++) { std::sort(cl[i].begin(), cl[i].end()); cl[i].erase(std::unique(cl[i].begin(), cl[i].end()), cl[i].end()); if (!cl[i].empty()) order.push_back(i); }
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return cl[a].size() > cl[b].size(); });
    for (size_t i : order) {
        auto it = suffix.find(cl[i]);
        if (it != suffix.end()) { off[i] = it->second; continue; }
        uint32_t at = (uint32_t)out.size();
        out.insert(out.end(), cl[i].begin(), cl[i].end()); out.push_back(0);
        for (size_t k = 0; k < cl[i].size(); k++) suffix.emplace(std::vector<uint16_t>(cl[i].begin() + k, cl[i].end()), at + (uint32_t)k);
        off[i] = at;
    }
    return off;
}

int Project::collisionFollowTerrain(int course, bool p2) {
    Course& C = courses[course];
    Geometry& g = p2 ? C.geo2p : C.geo1p;
    if (g.seg.empty()) return 0;
    std::map<std::array<int, 3>, uint32_t> orig;  // original model position -> vertex index
    for (uint32_t i = 0; i < g.verts.size(); i++) {
        uint32_t o = g.verts[i].off;
        std::array<int, 3> k = {(int16_t)be16(&g.origSeg[o]), (int16_t)be16(&g.origSeg[o + 2]), (int16_t)be16(&g.origSeg[o + 4])};
        orig.emplace(k, i);
    }
    int moved = 0;
    for (int ci : C.colls) {
        Collision& K = colls[ci];
        for (auto& t : K.tris) for (int v = 0; v < 3; v++) {
            std::array<int, 3> k = {(int)lrintf(t.v[v][0]), (int)lrintf(t.v[v][1]), (int)lrintf(t.v[v][2])};
            auto it = orig.find(k);
            if (it == orig.end()) continue;
            const GeoVtx& gv = g.verts[it->second];
            if (gv.x != k[0] || gv.y != k[1] || gv.z != k[2]) { t.v[v][0] = gv.x; t.v[v][1] = gv.y; t.v[v][2] = gv.z; K.dirty = true; moved++; }
        }
    }
    return moved;
}


// ---------------- waves ----------------
// Instruction patch points (USA Rev 1). Each is checked against the original opcode before use.
struct ImmPatch { uint32_t ram; uint32_t opMask; };   // upper 16 bits of the instruction must match
static const uint32_t W_LEVEL1P = 0x800EABEC, W_LEVEL2P = 0x800EAC00;
static const ImmPatch W_CALM = {0x80094974, 0x24040000}, W_ROUGH = {0x80094918, 0x24040000};
static const ImmPatch W_RANDRANGE = {0x80094990, 0x24010000}, W_RANDMIN = {0x8009499C, 0x24840000};
static const ImmPatch W_TIDECOURSE = {0x80051244, 0x24010000}, W_TIDE2 = {0x80051290, 0x2841FF00}, W_TIDE3 = {0x800512B4, 0x2841FF00};
static const ImmPatch W_SWELL = {0x800514A0, 0x24060000};

static bool immOk(const std::vector<uint8_t>& rom, const ImmPatch& p) { return (be32(&rom[ram2rom(p.ram)]) & 0xFFFF0000) == (p.opMask & 0xFFFF0000); }
static int16_t immGet(const std::vector<uint8_t>& rom, const ImmPatch& p) { return (int16_t)be16(&rom[ram2rom(p.ram) + 2]); }
static void immSet(std::vector<uint8_t>& rom, const ImmPatch& p, int16_t v) { put16(&rom[ram2rom(p.ram) + 2], (uint16_t)v); }

void Project::loadWaves() {
    WaveSettings w;
    bool ok = immOk(rom, W_CALM) && immOk(rom, W_ROUGH) && immOk(rom, W_RANDRANGE) && immOk(rom, W_RANDMIN) &&
              immOk(rom, W_TIDECOURSE) && (be32(&rom[ram2rom(W_TIDE2.ram)]) >> 16) == 0x2841 && (be32(&rom[ram2rom(W_TIDE3.ram)]) >> 16) == 0x2841 && immOk(rom, W_SWELL);
    if (ok) {
        for (int c = 0; c < NUM_COURSES; c++) { w.level1p[c] = (int16_t)be16(&rom[ram2rom(W_LEVEL1P) + 2 * c]); w.level2p[c] = (int16_t)be16(&rom[ram2rom(W_LEVEL2P) + 2 * c]); }
        w.ttCalm = immGet(rom, W_CALM); w.ttRough = immGet(rom, W_ROUGH);
        w.ttRandMin = immGet(rom, W_RANDMIN); w.ttRandMax = (int16_t)(w.ttRandMin + immGet(rom, W_RANDRANGE) - 1);
        int16_t tc = immGet(rom, W_TIDECOURSE); w.tideCourse = (tc >= 0 && tc < NUM_COURSES) ? tc : -1;
        w.tideLap2 = (int16_t)(immGet(rom, W_TIDE2) - 1); w.tideLap3 = (int16_t)(immGet(rom, W_TIDE3) - 1);
        w.swell = (int16_t)-immGet(rom, W_SWELL);
        w.valid = true;
    }
    waves = w; wavesOrig = w;
}

static void saveWaves(const WaveSettings& w, std::vector<uint8_t>& out) {
    auto clampi = [](int v, int lo, int hi) { return (int16_t)std::max(lo, std::min(hi, v)); };
    for (int c = 0; c < NUM_COURSES; c++) {
        put16(&out[ram2rom(W_LEVEL1P) + 2 * c], (uint16_t)clampi(w.level1p[c], 0, WAVE_MAX));
        put16(&out[ram2rom(W_LEVEL2P) + 2 * c], (uint16_t)clampi(w.level2p[c], 0, WAVE_MAX));
    }
    immSet(out, W_CALM, clampi(w.ttCalm, 0, WAVE_MAX)); immSet(out, W_ROUGH, clampi(w.ttRough, 0, WAVE_MAX));
    int mn = clampi(w.ttRandMin, 0, WAVE_MAX), mx = clampi(w.ttRandMax, mn, WAVE_MAX);
    immSet(out, W_RANDMIN, (int16_t)mn); immSet(out, W_RANDRANGE, (int16_t)(mx - mn + 1));
    immSet(out, W_TIDECOURSE, w.tideCourse >= 0 && w.tideCourse < NUM_COURSES ? w.tideCourse : 99);
    int l2 = clampi(w.tideLap2, -400, 0), l3 = clampi(w.tideLap3, -400, 0);
    immSet(out, W_TIDE2, (int16_t)(l2 + 1)); immSet(out, W_TIDE3, (int16_t)(l3 + 1));
    immSet(out, W_SWELL, (int16_t)-clampi(w.swell, 0, 300));
}

// ---------------- saving ----------------
struct Alloc {
    std::vector<uint8_t>& rom; uint32_t cur;
    uint32_t place(const std::vector<uint8_t>& data) {
        cur = (cur + 15) & ~15u;
        uint32_t at = cur;
        size_t need = at + data.size();
        if (need > rom.size()) {
            size_t ns = rom.size();
            while (ns < need) ns = ns < 0x1000000 ? ns + 0x400000 : ns * 2;
            rom.resize(ns, 0xFF);
        }
        memcpy(&rom[at], data.data(), data.size());
        cur = (uint32_t)need;
        return at;
    }
};

static void writeObjs(uint8_t* p, const std::vector<Obj>& objs) {
    size_t i = 0;
    for (; i < objs.size(); i++) { put16(p + i * 8, objs[i].x); put16(p + i * 8 + 2, objs[i].z); put16(p + i * 8 + 4, objs[i].type); put16(p + i * 8 + 6, objs[i].angle); }
    for (int k = 0; k < 4; k++) put16(p + i * 8 + k * 2, 0xFFFF);
}

bool Project::buildRom(std::vector<uint8_t>& out, std::string& report) {
    out = rom;
    char buf[256];
    // allocation area: after the last byte referenced by any known table
    uint32_t hi = ROM_DATA_END;
    for (int b = 0; b < SEG6_COUNT; b++) hi = std::max(hi, be32(&out[ram2rom(SEG6_ENTRIES + 0x20 * b) + 4]));
    for (int gi = 0; gi < 18; gi++) {
        uint32_t grp = ram2rom(be32(&out[ram2rom(GEO_LISTS + 4 * gi)]));
        for (uint32_t e = grp; be32(&out[e]); e += 16) hi = std::max(hi, be32(&out[e + 4]));
    }
    Alloc al{out, hi};
    int changedLists = 0, movedBlocks = 0, geoSaved = 0;

    // ---- object lists ----
    std::map<int, std::vector<uint8_t>> blockData;  // block -> new contents (only if grown)
    auto blockBytes = [&](int b) -> std::vector<uint8_t>& {
        auto it = blockData.find(b);
        if (it != blockData.end()) return it->second;
        uint32_t e = ram2rom(SEG6_ENTRIES + 0x20 * b);
        uint32_t s = be32(&out[e]), en = be32(&out[e + 4]);
        return blockData[b] = std::vector<uint8_t>(out.begin() + s, out.begin() + en);
    };
    for (auto& L : lists) {
        if (!L.dirty) continue;
        changedLists++;
        if (L.block < 0) {
            if (L.objs.size() > L.origCount) { snprintf(buf, sizeof buf, "List in %s has too many objects (max %zu).\n", kCourseNames[L.course], L.origCount); report += buf; return false; }
            writeObjs(&out[ram2rom(L.origAddr)], L.objs);
            continue;
        }
        std::vector<uint8_t>& bd = blockBytes(L.block);
        uint32_t off = L.origAddr - SEG6_RAM;
        uint32_t newAddr = L.origAddr;
        if (L.objs.size() <= L.origCount) {
            writeObjs(&bd[off], L.objs);
        } else {
            while (bd.size() % 8) bd.push_back(0);
            uint32_t at = (uint32_t)bd.size();
            bd.resize(at + (L.objs.size() + 1) * 8);
            writeObjs(&bd[at], L.objs);
            newAddr = SEG6_RAM + at;
        }
        for (uint32_t slot : L.slots) put32(&out[slot], newAddr);
    }
    // ---- collision ----
    int collSaved = 0;
    for (auto& K : colls) {
        if (!K.dirty) continue;
        collSaved++;
        std::vector<uint8_t>& bd = blockBytes(K.block);
        auto place = [&](uint32_t origRam, size_t cap, const std::vector<uint8_t>& data) -> uint32_t {
            if (data.size() <= cap) { memcpy(&bd[origRam - SEG6_RAM], data.data(), data.size()); return origRam; }
            while (bd.size() % 16) bd.push_back(0);
            uint32_t at = (uint32_t)bd.size(); bd.insert(bd.end(), data.begin(), data.end());
            return SEG6_RAM + at;
        };
        if (K.has3 && !(K.tris.empty() && K.cells3 == 0)) {
            GridDesc g = K.g3; uint32_t oldCells = K.cells3;
            float mnx = 1e9f, mnz = 1e9f, mxx = -1e9f, mxz = -1e9f;
            std::vector<std::array<float, 6>> boxes;
            for (auto& t : K.tris) {
                boxes.push_back({t.v[0][0], t.v[0][2], t.v[1][0], t.v[1][2], t.v[2][0], t.v[2][2]});
                for (int v = 0; v < 3; v++) { mnx = std::min(mnx, t.v[v][0]); mnz = std::min(mnz, t.v[v][2]); mxx = std::max(mxx, t.v[v][0]); mxz = std::max(mxz, t.v[v][2]); }
            }
            if (K.tris.size() > 65535) { report += "Too many collision triangles.\n"; return false; }
            if (!K.tris.empty()) fitGrid(g, mnx, mnz, mxx, mxz, K.ext3);
            std::vector<uint8_t> tris(K.tris.size() * 64);
            for (size_t i = 0; i < K.tris.size(); i++) collTriToRecord(K.tris[i], &tris[i * 64]);
            auto cl = buildCells(g, boxes, 3, 16);  // triangles push out up to 16 units
            std::vector<uint16_t> ent; std::vector<uint32_t> offs = packLists(cl, ent);
            std::vector<uint8_t> lists(ent.size() * 2), cells(cellCount(g) * 2);
            for (size_t i = 0; i < ent.size(); i++) put16(&lists[i * 2], ent[i]);
            for (size_t i = 0; i < offs.size(); i++) { if (offs[i] > 0xFFFF) { report += "Collision grid too large.\n"; return false; } put16(&cells[i * 2], (uint16_t)offs[i]); }
            if (getenv("WR64_DEBUG")) fprintf(stderr, "3D blk %d tris %zu/%zu lists %zu/%u cells %zu/%u\n", K.block, tris.size(), K.origTris * 64, lists.size(), K.cap3Lists, cells.size(), oldCells * 2);
            uint32_t nt = place(K.a3[1], K.origTris * 64, tris);
            uint32_t nl = place(K.a3[2], K.cap3Lists, lists);
            uint32_t nc = place(K.a3[3], (size_t)oldCells * 2, cells);
            write3D(&bd[K.a3[0] - SEG6_RAM], g);
            uint32_t np[4] = {K.a3[0], nt, nl, nc};
            for (int k = 1; k < 4; k++) for (uint32_t slot : K.slots3[k]) put32(&out[slot], np[k]);
        }
        if (K.has2 && !(K.walls.empty() && K.cells2 == 0)) {
            GridDesc g = K.g2; uint32_t oldCells = K.cells2;
            if (K.walls.size() > 255) { report += "Too many boundary walls (max 255 per course).\n"; return false; }
            float mnx = 1e9f, mnz = 1e9f, mxx = -1e9f, mxz = -1e9f;
            std::vector<std::array<float, 6>> boxes;
            for (auto& w : K.walls) {
                boxes.push_back({w.x0, w.z0, w.x1, w.z1, 0, 0});
                mnx = std::min({mnx, w.x0, w.x1}); mnz = std::min({mnz, w.z0, w.z1}); mxx = std::max({mxx, w.x0, w.x1}); mxz = std::max({mxz, w.z0, w.z1});
            }
            if (!K.walls.empty()) fitGrid(g, mnx, mnz, mxx, mxz, K.ext2);
            std::vector<uint8_t> segs((K.walls.size() + 1) * 32, 0);
            for (size_t i = 0; i < K.walls.size(); i++) wallToRecord(K.walls[i], &segs[(i + 1) * 32]);
            auto cl = buildCells(g, boxes, 2, 40);  // walls push out up to 32 units
            std::vector<uint16_t> ent; std::vector<uint32_t> offs = packLists(cl, ent);
            std::vector<uint8_t> lists(ent.size()), cells(cellCount(g) * 2);
            for (size_t i = 0; i < ent.size(); i++) lists[i] = (uint8_t)ent[i];
            for (size_t i = 0; i < offs.size(); i++) { if (offs[i] > 0x7FFF) { report += "Wall grid too large.\n"; return false; } put16(&cells[i * 2], (uint16_t)offs[i]); }
            if (getenv("WR64_DEBUG")) fprintf(stderr, "2D blk %d segs %zu/%zu lists %zu/%u cells %zu/%u\n", K.block, segs.size(), (K.origWalls + 1) * 32, lists.size(), K.cap2Lists, cells.size(), oldCells * 2);
            uint32_t ns = place(K.a2[1], (K.origWalls + 1) * 32, segs);
            uint32_t nl = place(K.a2[2], K.cap2Lists, lists);
            uint32_t nc = place(K.a2[3], (size_t)oldCells * 2, cells);
            write2D(&bd[K.a2[0] - SEG6_RAM], g, K.wallHeight);
            uint32_t np[4] = {K.a2[0], ns, nl, nc};
            for (int k = 1; k < 4; k++) for (uint32_t slot : K.slots2[k]) put32(&out[slot], np[k]);
        }
    }
    for (auto& kv : blockData) {
        int b = kv.first; std::vector<uint8_t>& bd = kv.second;
        while (bd.size() % 16) bd.push_back(0);
        if (bd.size() > SEG6_MAX) { snprintf(buf, sizeof buf, "Too many objects on course block %d (%zu bytes, max %u).\n", b, bd.size(), SEG6_MAX); report += buf; return false; }
        uint32_t e = ram2rom(SEG6_ENTRIES + 0x20 * b);
        uint32_t s = be32(&out[e]), en = be32(&out[e + 4]);
        if (bd.size() <= en - s) { memcpy(&out[s], bd.data(), bd.size()); }
        else { uint32_t at = al.place(bd); put32(&out[e], at); put32(&out[e + 4], at + (uint32_t)bd.size()); movedBlocks++; }
    }
    // ---- geometry ----
    for (auto& C : courses) {
        for (Geometry* g : {&C.geo1p, &C.geo2p}) {
            if (!g->dirty) continue;
            std::vector<uint8_t> comp = mio0::compress(g->seg);
            uint32_t oldS = g->romStart, oldE = g->romEnd, ns, ne;
            // find the real slot size (next MIO0 / data after it)
            if (comp.size() <= oldE - oldS) { memcpy(&out[oldS], comp.data(), comp.size()); ns = oldS; ne = oldE; }
            else { ns = al.place(comp); ne = ns + (uint32_t)comp.size(); movedBlocks++; }
            for (int gi = 0; gi < 18; gi++) {
                uint32_t grp = ram2rom(be32(&out[ram2rom(GEO_LISTS + 4 * gi)]));
                for (uint32_t e = grp; be32(&out[e]); e += 16) if (be32(&out[e]) == oldS && be32(&out[e + 8]) == 5) { put32(&out[e], ns); put32(&out[e + 4], ne); }
            }
            geoSaved++;
        }
    }
    if (waves.valid && waves.dirty) saveWaves(waves, out);
    fixCrc(out);
    snprintf(buf, sizeof buf, "Saved %d object list(s), %d collision set(s), %d terrain model(s)%s; %d block(s) moved to free space. ROM size %u MB.",
             changedLists, collSaved, geoSaved, waves.dirty ? " and the wave settings" : "", movedBlocks, (unsigned)(out.size() >> 20));
    report += buf;
    return true;
}

}
