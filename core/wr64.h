// Wave Race 64 (USA Rev 1) course data model.
// Copyright (c) 2026 Muyrec. MIT License.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <map>

namespace wr64 {

static const int NUM_COURSES = 9;
extern const char* kCourseNames[NUM_COURSES];

// ---------- course objects (buoys, markers, stunt objects, start line) ----------
struct Obj { int16_t x = 0, z = 0, type = 0, angle = 0; };

struct ObjTypeInfo { const char* name; uint32_t rgba; };
ObjTypeInfo objTypeInfo(int type);   // display name + colour for a type id
const int NUM_OBJ_TYPES = 33;

struct ObjList {
    int course = 0;
    int block = -1;            // seg6 block index, -1 = list stored in main code data
    uint32_t origAddr = 0;     // RAM address the list had when loaded
    size_t origCount = 0;
    std::vector<Obj> objs;
    std::vector<uint32_t> slots;      // ROM offsets of pointer-table entries using this list
    std::vector<std::string> usedBy;  // human readable modes
    bool dirty = false;
};

// ---------- course geometry ----------
struct GeoVtx {
    uint32_t off;                // offset of the vertex inside the decompressed segment
    int16_t x, y, z;
    int16_t s, t;
    uint8_t r, g, b, a;
};

struct Texture {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;   // w*h*4
    bool mirrorS = false, mirrorT = false, clampS = false, clampT = false;
};

struct GeoTri { uint32_t v[3]; int tex; bool lit; float su, sv, ou, ov; };

struct Geometry {
    int geoIndex = -1;                 // index into geometry table (0..17)
    uint32_t romStart = 0, romEnd = 0; // compressed segment D in ROM
    uint32_t texRomStart = 0, texRomEnd = 0; // compressed segment E in ROM (textures)
    std::vector<uint8_t> seg;          // decompressed segment D (editable)
    std::vector<uint8_t> origSeg;
    std::vector<uint8_t> texSeg;       // decompressed segment E
    std::vector<GeoVtx> verts;         // unique vertices (by offset)
    std::map<uint32_t, uint32_t> vIndex; // offset -> verts index
    std::vector<GeoTri> tris;
    std::vector<Texture> textures;
    bool dirty = false;
    void setVertex(uint32_t idx, int16_t x, int16_t y, int16_t z);
    void setVertexColor(uint32_t idx, uint8_t r, uint8_t g, uint8_t b);
};

// ---------- collision ----------
// 3D: solid triangles the riders bump into (rocks, piers, walls). 2D: vertical boundary walls (shorelines, course edges).
struct CollTri { float v[3][3]; };            // A, B, C
struct CollWall { float x0, z0, x1, z1; };    // open-water side is to the left of x0,z0 -> x1,z1
struct GridDesc { int32_t minX, minZ, rangeX, rangeZ, cellsX, cellsZ, bitsX, bitsZ, shiftX, shiftZ; int flag; };

struct Collision {
    int course = 0;
    int block = -1;
    std::string label;
    // 3D triangles
    GridDesc g3; std::vector<CollTri> tris; size_t origTris = 0;
    uint32_t a3[4] = {0, 0, 0, 0};            // RAM: desc, tris, lists, cells
    uint32_t cap3Lists = 0, cells3 = 0;
    std::vector<uint32_t> slots3[4];
    // 2D walls
    GridDesc g2; float wallHeight = 20; std::vector<CollWall> walls; size_t origWalls = 0;
    uint32_t a2[4] = {0, 0, 0, 0};            // RAM: desc, segs, lists, cells
    uint32_t cap2Lists = 0, cells2 = 0;
    std::vector<uint32_t> slots2[4];
    float ext3[4] = {1e30f, 1e30f, -1e30f, -1e30f}, ext2[4] = {1e30f, 1e30f, -1e30f, -1e30f};  // original data extents (minX,minZ,maxX,maxZ)
    bool has3 = false, has2 = false;
    bool dirty = false;
};

// ---------- waves ----------
// Wave strength seeds the game's water grid at the start of a race (higher = rougher water).
struct WaveSettings {
    bool valid = false;
    int16_t level1p[NUM_COURSES] = {}, level2p[NUM_COURSES] = {};  // per course, 1-player and 2-player races
    int16_t ttCalm = 10, ttRough = 40, ttRandMin = 10, ttRandMax = 40; // Time Trial wave options
    int16_t tideCourse = 7;            // course whose water drops on laps 2 and 3 (-1 = none)
    int16_t tideLap2 = -100, tideLap3 = -150;  // water level on those laps (0 = normal)
    int16_t swell = 50;                // strength of the roaming swell maker (1-player, not Twilight City)
    bool dirty = false;
};
static const int WAVE_MAX = 80;      // above this the game's wave heights can overflow

struct Course {
    int id = 0;
    std::vector<int> lists;        // indices into Project::lists
    std::vector<int> colls;        // indices into Project::colls
    Geometry geo1p, geo2p;
    bool geoLoaded = false;
};

class Project {
public:
    bool load(const std::vector<uint8_t>& romBytes, std::string& err);
    bool buildRom(std::vector<uint8_t>& out, std::string& report);
    bool loadGeometry(int course);   // lazy, decodes display lists + textures
    // Moves collision corners that sit on terrain vertices to where those vertices are now. Returns corners moved.
    int collisionFollowTerrain(int course, bool p2);
    std::vector<ObjList> lists;
    std::vector<Collision> colls;
    WaveSettings waves, wavesOrig;
    Course courses[NUM_COURSES];
    std::vector<uint8_t> rom;        // big-endian .z64 image as loaded
    bool anyDirty() const;
private:
    bool decodeGeometry(Geometry& g, int geoIndex);
    void loadCollision();
    void loadWaves();
};

uint32_t be32(const uint8_t* p);
uint16_t be16(const uint8_t* p);
void put32(uint8_t* p, uint32_t v);
void put16(uint8_t* p, uint16_t v);
bool collTriFromRecord(const uint8_t* p, CollTri& t);
void collTriToRecord(const CollTri& t, uint8_t* p);
bool normalizeRom(std::vector<uint8_t>& rom, std::string& err);  // byte order -> z64
void fixCrc(std::vector<uint8_t>& rom);

}
