// Wave Race 64 Map Editor - main application (Windows / Android / Linux).
// Copyright (c) 2026 Muyrec. MIT License.
#include <SDL.h>
#include "glfuncs.h"
#include "imgui.h"
#include "imgui_impl_sdl2.h"
#include "imgui_impl_opengl3.h"
#include "platform.h"
#include "../core/wr64.h"
#include "font_roboto.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <algorithm>
#include <set>
#include <array>

using namespace wr64;

#if !defined(__ANDROID__)
#define WR_GL_DEF(type, name) type wr_##name;
WR_GL_LIST(WR_GL_DEF)
bool wrLoadGL() {
    bool ok = true;
#define WR_GL_LOAD(type, name) wr_##name = (type)SDL_GL_GetProcAddress(#name); if (!wr_##name && strcmp(#name, "glGenVertexArrays") && strcmp(#name, "glBindVertexArray")) ok = false;
    WR_GL_LIST(WR_GL_LOAD)
    return ok;
}
#endif

// ------------------------------------------------------------ math
struct V3 { float x, y, z; };
static V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static V3 norm(V3 a) { float l = sqrtf(dot(a, a)); return l > 0 ? a * (1 / l) : a; }
struct M4 { float m[16]; };
static M4 mul(const M4& a, const M4& b) { M4 r; for (int c = 0; c < 4; c++) for (int rr = 0; rr < 4; rr++) { float s = 0; for (int k = 0; k < 4; k++) s += a.m[k * 4 + rr] * b.m[c * 4 + k]; r.m[c * 4 + rr] = s; } return r; }
static M4 perspective(float fovy, float aspect, float n, float f) { float t = 1 / tanf(fovy / 2); M4 r = {}; r.m[0] = t / aspect; r.m[5] = t; r.m[10] = (f + n) / (n - f); r.m[11] = -1; r.m[14] = 2 * f * n / (n - f); return r; }
static M4 lookAt(V3 eye, V3 at, V3 up) {
    V3 f = norm(at - eye), s = norm(cross(f, up)), u = cross(s, f); M4 r = {};
    r.m[0] = s.x; r.m[4] = s.y; r.m[8] = s.z; r.m[1] = u.x; r.m[5] = u.y; r.m[9] = u.z; r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
    r.m[12] = -dot(s, eye); r.m[13] = -dot(u, eye); r.m[14] = dot(f, eye); r.m[15] = 1; return r;
}

// ------------------------------------------------------------ GL helpers
static GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
#ifdef WR_GLES
    const char* hdr = type == GL_VERTEX_SHADER ? "#version 100\nprecision highp float;\n" : "#version 100\nprecision mediump float;\n";
#else
    const char* hdr = "#version 120\n";
#endif
    const char* srcs[2] = {hdr, src}; glShaderSource(s, 2, srcs, nullptr); glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[1024]; glGetShaderInfoLog(s, 1024, nullptr, log); SDL_Log("shader: %s", log); }
    return s;
}
struct Prog { GLuint id = 0; GLint uMvp = -1, uTex = -1, uUseTex = -1, uTint = -1; };
static Prog makeProg() {
    const char* vs = "attribute vec3 aPos; attribute vec2 aUV; attribute vec4 aCol; uniform mat4 uMvp; varying vec2 vUV; varying vec4 vCol;"
                     "void main(){ vUV=aUV; vCol=aCol; gl_Position=uMvp*vec4(aPos,1.0); }";
    const char* fs = "varying vec2 vUV; varying vec4 vCol; uniform sampler2D uTex; uniform float uUseTex; uniform vec4 uTint;"
                     "void main(){ vec4 t = mix(vec4(1.0), texture2D(uTex, vUV), uUseTex); vec4 c = t*vCol*uTint; if(c.a<0.05) discard; gl_FragColor=c; }";
    Prog p; p.id = glCreateProgram();
    glAttachShader(p.id, compile(GL_VERTEX_SHADER, vs)); glAttachShader(p.id, compile(GL_FRAGMENT_SHADER, fs));
    glBindAttribLocation(p.id, 0, "aPos"); glBindAttribLocation(p.id, 1, "aUV"); glBindAttribLocation(p.id, 2, "aCol");
    glLinkProgram(p.id);
    p.uMvp = glGetUniformLocation(p.id, "uMvp"); p.uTex = glGetUniformLocation(p.id, "uTex");
    p.uUseTex = glGetUniformLocation(p.id, "uUseTex"); p.uTint = glGetUniformLocation(p.id, "uTint");
    return p;
}
struct RV { float x, y, z, u, v; uint8_t r, g, b, a; };
static void drawArrays(const Prog& p, GLuint vbo, GLenum mode, int first, int count) {
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1); glEnableVertexAttribArray(2);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(RV), (void*)0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(RV), (void*)12);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(RV), (void*)20);
    glDrawArrays(mode, first, count);
}

// ------------------------------------------------------------ editor state
enum class Mode { Objects, Terrain, Collision, Waves };
enum class Tool { Select, Rotate, Add, Camera, Raise, Lower, Smooth, Flatten, Paint, Corner, WallPoint, WallDraw, CollDelete, SolidAdd, SolidRemove };

struct Undo {
    bool terrain = false;
    bool waves = false; WaveSettings wBefore2, wAfter2;
    int coll = -1; std::vector<CollTri> tBefore, tAfter; std::vector<CollWall> wBefore, wAfter;
    int list = -1; std::vector<Obj> before, after;
    int course = 0; bool p2 = false; std::vector<GeoVtx> vBefore, vAfter;
};

struct GeoGpu { GLuint vbo = 0; struct Batch { int tex, first, count; }; std::vector<Batch> batches; std::vector<GLuint> texIds; const Geometry* src = nullptr; bool dirty = true; };

struct App {
    SDL_Window* win = nullptr;
    Project proj; bool loaded = false; std::string romName;
    int course = 1; Mode mode = Mode::Objects; Tool tool = Tool::Select;
    int listSel = -1; int objSel = -1; bool showOtherLists = false; bool showRoute = true;
    bool use2p = false; int vtxSel = -1; bool weld = true; bool showWater = true; bool wire = false;
    float brushR = 600, brushK = 300; float paint[3] = {0.4f, 0.7f, 0.3f};
    int addType = 6;
    // camera
    V3 target = {0, 0, 0}; float yaw = 0.0f, pitch = 0.9f, dist = 16000; bool topView = true;
    M4 view, proj4, vp; int vw = 1, vh = 1;
    Prog prog; GeoGpu gpu; GLuint dynVbo = 0, whiteTex = 0;
    std::vector<Undo> undo, redo;
    std::string status = "Open your Wave Race 64 (USA) v1.1 ROM to start.";
    float statusTime = 0;
    // interaction
    bool dragging = false; float lastX = 0, lastY = 0; int fingers = 0; bool gesture = false;
    bool strokeActive = false; Undo pending; float flattenY = 0; V3 brushHit = {0, 0, 0}; bool brushHitValid = false;
    std::map<uint64_t, std::vector<uint32_t>> weldGroups; const Geometry* weldFor = nullptr;
    bool showHelp = false; bool panelOpen = true; float scale = 1; bool confirmQuit = false; bool quitNow = false; bool notOnDisk = false;
    bool editOn = false;
    int previewLap = 1; bool previewWaves = true; float waveTime = 0;
    int collSel = -1; int cornerTri = -1, cornerV = -1; int wallSel = -1, wallEnd = 0; bool showTris = true, showWalls = true, showCollAlways = false;
    bool drawingWall = false; V3 wallA = {0, 0, 0}, wallB = {0, 0, 0};
};
static App A;
static int gForceTab = -1;
static ImFont* gBigFont = nullptr;
static const int kCatOf6[6] = {0, 1, 2, 3, 0, 1}; static const int kCatTriple[3] = {0, 1, 4};

static void setStatus(const std::string& s) { A.status = s; A.statusTime = 6; }
static Geometry* curGeo() {
    if (!A.loaded) return nullptr;
    Course& C = A.proj.courses[A.course];
    if (A.use2p && A.course > 0 && !C.geo2p.tris.empty()) return &C.geo2p;
    return &C.geo1p;
}
static ObjList* curList() { return (A.loaded && A.listSel >= 0 && A.listSel < (int)A.proj.lists.size()) ? &A.proj.lists[A.listSel] : nullptr; }

static Collision* curColl() {
    if (!A.loaded) return nullptr;
    auto& v = A.proj.courses[A.course].colls;
    if (v.empty()) return nullptr;
    if (A.collSel < 0 || std::find(v.begin(), v.end(), A.collSel) == v.end()) A.collSel = v[0];
    return &A.proj.colls[A.collSel];
}
static Undo beginCollEdit() { Undo u; Collision* K = curColl(); u.coll = A.collSel; if (K) { u.tBefore = K->tris; u.wBefore = K->walls; } return u; }
static void endCollEdit(Undo u) {
    Collision* K = curColl(); if (!K) return;
    u.tAfter = K->tris; u.wAfter = K->walls;
    bool changed = u.tAfter.size() != u.tBefore.size() || u.wAfter.size() != u.wBefore.size() ||
                   (u.tAfter.size() && memcmp(u.tAfter.data(), u.tBefore.data(), u.tAfter.size() * sizeof(CollTri))) ||
                   (u.wAfter.size() && memcmp(u.wAfter.data(), u.wBefore.data(), u.wAfter.size() * sizeof(CollWall)));
    if (changed) { K->dirty = true; A.undo.push_back(u); if (A.undo.size() > 200) A.undo.erase(A.undo.begin()); A.redo.clear(); }
}

static void frameCourse() {
    Geometry* g = curGeo();
    float mnx = 1e9, mxx = -1e9, mnz = 1e9, mxz = -1e9;
    ObjList* L = curList();
    if (L && L->objs.size() > 2) { for (auto& o : L->objs) { mnx = std::min(mnx, (float)o.x); mxx = std::max(mxx, (float)o.x); mnz = std::min(mnz, (float)o.z); mxz = std::max(mxz, (float)o.z); } mnx -= 1500; mxx += 1500; mnz -= 1500; mxz += 1500; }
    else if (g) for (auto& v : g->verts) { mnx = std::min(mnx, (float)v.x); mxx = std::max(mxx, (float)v.x); mnz = std::min(mnz, (float)v.z); mxz = std::max(mxz, (float)v.z); }
    if (mnx > mxx) { mnx = -8000; mxx = 8000; mnz = -8000; mxz = 8000; }
    A.target = {(mnx + mxx) / 2, 0, (mnz + mxz) / 2};
    A.dist = std::max(mxx - mnx, mxz - mnz) * 0.9f + 2000;
}

static void selectCourse(int c) {
    A.course = c; A.objSel = -1; A.vtxSel = -1; A.collSel = -1; A.cornerTri = -1; A.wallSel = -1;
    A.proj.loadGeometry(c);
    A.listSel = A.proj.courses[c].lists.empty() ? -1 : A.proj.courses[c].lists[0];
    A.gpu.dirty = true; frameCourse();
}

static void loadRomBytes(std::vector<uint8_t> data, const std::string& name) {
    std::string err;
    Project p;
    if (!p.load(data, err)) { setStatus(err); return; }
    A.proj = std::move(p); A.loaded = true; A.romName = name; A.notOnDisk = false;
    A.undo.clear(); A.redo.clear();
    selectCourse(1);
    setStatus("Loaded " + name);
}

static void doSave() {
    std::vector<uint8_t> out; std::string rep;
    if (!A.proj.buildRom(out, rep)) { setStatus("Save failed: " + rep); return; }
    int keepCourse = A.course; int keepList = A.listSel; bool keep2p = A.use2p; Mode keepMode = A.mode;
    Project p; std::string err;
    if (p.load(out, err)) { A.proj = std::move(p); A.undo.clear(); A.redo.clear(); selectCourse(keepCourse); if (keepList < (int)A.proj.lists.size()) A.listSel = keepList; A.use2p = keep2p; A.mode = keepMode; }
    setStatus(rep);
    A.notOnDisk = true;
    platform::saveRom(out, "Wave Race 64 (edited).z64", [](bool ok, std::string msg) { setStatus(msg); if (ok) A.notOnDisk = false; });
}

// ------------------------------------------------------------ undo
static void pushUndo(Undo u) { A.undo.push_back(std::move(u)); if (A.undo.size() > 200) A.undo.erase(A.undo.begin()); A.redo.clear(); }
static void applyVerts(int course, bool p2, const std::vector<GeoVtx>& vs) {
    Geometry& g = p2 ? A.proj.courses[course].geo2p : A.proj.courses[course].geo1p;
    for (uint32_t i = 0; i < vs.size() && i < g.verts.size(); i++) {
        const GeoVtx& v = vs[i]; GeoVtx& c = g.verts[i];
        if (c.x != v.x || c.y != v.y || c.z != v.z) g.setVertex(i, v.x, v.y, v.z);
        if (c.r != v.r || c.g != v.g || c.b != v.b) g.setVertexColor(i, v.r, v.g, v.b);
    }
    A.gpu.dirty = true;
}
static void doUndo(bool redo) {
    auto& from = redo ? A.redo : A.undo; auto& to = redo ? A.undo : A.redo;
    if (from.empty()) return;
    Undo u = from.back(); from.pop_back();
    if (u.waves) { A.proj.waves = redo ? u.wAfter2 : u.wBefore2; A.proj.waves.dirty = true; }
    else if (u.coll >= 0) { Collision& K = A.proj.colls[u.coll]; K.tris = redo ? u.tAfter : u.tBefore; K.walls = redo ? u.wAfter : u.wBefore; K.dirty = true; A.cornerTri = -1; A.wallSel = -1; }
    else if (u.terrain) { applyVerts(u.course, u.p2, redo ? u.vAfter : u.vBefore); }
    else { ObjList& L = A.proj.lists[u.list]; L.objs = redo ? u.after : u.before; L.dirty = true; if (A.objSel >= (int)L.objs.size()) A.objSel = (int)L.objs.size() - 1; }
    to.push_back(u);
}
static Undo beginObjEdit() { Undo u; u.list = A.listSel; u.before = curList()->objs; return u; }
static void endObjEdit(Undo u) { ObjList* L = curList(); u.after = L->objs; L->dirty = true; pushUndo(u); }

// ------------------------------------------------------------ geometry upload
static void uploadGeometry() {
    Geometry* g = curGeo();
    GeoGpu& G = A.gpu;
    if (!G.vbo) glGenBuffers(1, &G.vbo);
    if (G.src != g) { if (!G.texIds.empty()) glDeleteTextures((GLsizei)G.texIds.size(), G.texIds.data()); G.texIds.clear(); G.src = g; }
    G.batches.clear();
    if (!g) { G.dirty = false; return; }
    if (G.texIds.empty() && !g->textures.empty()) {
        G.texIds.resize(g->textures.size());
        glGenTextures((GLsizei)G.texIds.size(), G.texIds.data());
        for (size_t i = 0; i < g->textures.size(); i++) {
            const Texture& t = g->textures[i];
            glBindTexture(GL_TEXTURE_2D, G.texIds[i]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t.w, t.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, t.rgba.data());
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            bool potW = (t.w & (t.w - 1)) == 0, potH = (t.h & (t.h - 1)) == 0;
            GLint ws = (t.clampS || !potW) ? GL_CLAMP_TO_EDGE : t.mirrorS ? GL_MIRRORED_REPEAT : GL_REPEAT;
            GLint wt = (t.clampT || !potH) ? GL_CLAMP_TO_EDGE : t.mirrorT ? GL_MIRRORED_REPEAT : GL_REPEAT;
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, ws); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wt);
        }
    }
    std::vector<int> order(g->tris.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = (int)i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return g->tris[a].tex < g->tris[b].tex; });
    std::vector<RV> buf; buf.reserve(order.size() * 3);
    V3 L = norm({0.4f, 0.8f, 0.3f});
    for (int ti : order) {
        const GeoTri& t = g->tris[ti];
        if (G.batches.empty() || G.batches.back().tex != t.tex) G.batches.push_back({t.tex, (int)buf.size(), 0});
        for (int k = 0; k < 3; k++) {
            const GeoVtx& v = g->verts[t.v[k]];
            RV r; r.x = v.x; r.y = v.y; r.z = v.z; r.u = v.s * t.su + t.ou; r.v = v.t * t.sv + t.ov;
            if (t.lit) {
                V3 n = {(int8_t)v.r / 127.0f, (int8_t)v.g / 127.0f, (int8_t)v.b / 127.0f};
                float s = 0.55f + 0.45f * std::max(0.0f, dot(norm(n), L)); uint8_t c = (uint8_t)(255 * s);
                r.r = r.g = r.b = c; r.a = 255;
            } else { r.r = v.r; r.g = v.g; r.b = v.b; r.a = 255; }
            buf.push_back(r);
        }
        G.batches.back().count += 3;
    }
    glBindBuffer(GL_ARRAY_BUFFER, G.vbo);
    glBufferData(GL_ARRAY_BUFFER, buf.size() * sizeof(RV), buf.data(), GL_DYNAMIC_DRAW);
    G.dirty = false;
}

static void buildWeld(Geometry* g) {
    A.weldGroups.clear(); A.weldFor = g;
    if (!g) return;
    for (uint32_t i = 0; i < g->verts.size(); i++) {
        const GeoVtx& v = g->verts[i];
        uint64_t k = ((uint64_t)(uint16_t)v.x << 32) | ((uint64_t)(uint16_t)v.y << 16) | (uint16_t)v.z;
        A.weldGroups[k].push_back(i);
    }
}
static std::vector<uint32_t> weldOf(Geometry* g, uint32_t idx) {
    if (!A.weld) return {idx};
    if (A.weldFor != g) buildWeld(g);
    for (auto& kv : A.weldGroups) for (uint32_t i : kv.second) if (i == idx) return kv.second;
    return {idx};
}

// ------------------------------------------------------------ camera / picking
static V3 eyePos() {
    float p = A.topView ? 1.55f : A.pitch;
    return A.target + V3{cosf(p) * sinf(A.yaw), sinf(p), cosf(p) * cosf(A.yaw)} * A.dist;
}
static void updateMatrices() {
    A.view = lookAt(eyePos(), A.target, A.topView ? V3{-sinf(A.yaw), 0, -cosf(A.yaw)} : V3{0, 1, 0});
    A.proj4 = perspective(0.9f, (float)A.vw / std::max(1, A.vh), std::max(10.0f, A.dist * 0.01f), A.dist * 20 + 60000);
    A.vp = mul(A.proj4, A.view);
}
static bool project(V3 p, float& sx, float& sy) {
    const float* m = A.vp.m;
    float x = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12], y = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13], w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
    if (w <= 0.001f) return false;
    sx = (x / w * 0.5f + 0.5f) * A.vw; sy = (1 - (y / w * 0.5f + 0.5f)) * A.vh; return true;
}
static void screenRay(float sx, float sy, V3& o, V3& d) {
    V3 eye = eyePos(); V3 f = norm(A.target - eye); V3 up = A.topView ? V3{-sinf(A.yaw), 0, -cosf(A.yaw)} : V3{0, 1, 0};
    V3 r = norm(cross(f, up)); V3 u = cross(r, f);
    float t = tanf(0.45f), asp = (float)A.vw / std::max(1, A.vh);
    float nx = (sx / A.vw * 2 - 1) * t * asp, ny = (1 - sy / A.vh * 2) * t;
    o = eye; d = norm(f + r * nx + u * ny);
}
static bool rayPlaneY(V3 o, V3 d, float y, V3& hit) { if (fabsf(d.y) < 1e-5f) return false; float t = (y - o.y) / d.y; if (t < 0) return false; hit = o + d * t; return true; }
static bool rayTerrain(V3 o, V3 d, V3& hit) {
    Geometry* g = curGeo(); float best = 1e30f; bool any = false;
    if (g) for (auto& t : g->tris) {
        const GeoVtx &a = g->verts[t.v[0]], &b = g->verts[t.v[1]], &c = g->verts[t.v[2]];
        V3 p0 = {(float)a.x, (float)a.y, (float)a.z}, e1 = V3{(float)b.x, (float)b.y, (float)b.z} - p0, e2 = V3{(float)c.x, (float)c.y, (float)c.z} - p0;
        V3 pv = cross(d, e2); float det = dot(e1, pv); if (fabsf(det) < 1e-6f) continue;
        float inv = 1 / det; V3 tv = o - p0; float u = dot(tv, pv) * inv; if (u < 0 || u > 1) continue;
        V3 qv = cross(tv, e1); float v = dot(d, qv) * inv; if (v < 0 || u + v > 1) continue;
        float tt = dot(e2, qv) * inv; if (tt > 0 && tt < best) { best = tt; any = true; }
    }
    if (any) { hit = o + d * best; return true; }
    return rayPlaneY(o, d, 0, hit);
}
static int pickObject(float sx, float sy) {
    ObjList* L = curList(); if (!L) return -1;
    int best = -1; float bd = 40 * A.scale;
    for (size_t i = 0; i < L->objs.size(); i++) {
        float px, py; if (!project({(float)L->objs[i].x, 60, (float)L->objs[i].z}, px, py)) continue;
        float d = hypotf(px - sx, py - sy); if (d < bd) { bd = d; best = (int)i; }
    }
    return best;
}
static int pickVertex(float sx, float sy) {
    Geometry* g = curGeo(); if (!g) return -1;
    int best = -1; float bd = 30 * A.scale;
    for (size_t i = 0; i < g->verts.size(); i++) {
        float px, py; if (!project({(float)g->verts[i].x, (float)g->verts[i].y, (float)g->verts[i].z}, px, py)) continue;
        float d = hypotf(px - sx, py - sy); if (d < bd) { bd = d; best = (int)i; }
    }
    return best;
}

// ------------------------------------------------------------ brushes
static void applyBrush(float dt) {
    Geometry* g = curGeo(); if (!g || !A.brushHitValid) return;
    float r = A.brushR; V3 h = A.brushHit;
    std::vector<std::pair<uint32_t, float>> in;
    float avg = 0, wsum = 0;
    for (uint32_t i = 0; i < g->verts.size(); i++) {
        const GeoVtx& v = g->verts[i];
        float d = hypotf(v.x - h.x, v.z - h.z); if (d >= r) continue;
        float f = 1 - d / r; f = f * f * (3 - 2 * f);
        in.push_back({i, f}); avg += v.y * f; wsum += f;
    }
    if (in.empty()) return;
    avg /= std::max(wsum, 1e-4f);
    for (auto& p : in) {
        const GeoVtx& v = g->verts[p.first]; float f = p.second;
        float y = v.y;
        switch (A.tool) {
            case Tool::Raise: y += A.brushK * f * dt; break;
            case Tool::Lower: y -= A.brushK * f * dt; break;
            case Tool::Smooth: y += (avg - y) * std::min(1.0f, 3 * f * dt * A.brushK / 300); break;
            case Tool::Flatten: y += (A.flattenY - y) * std::min(1.0f, 3 * f * dt * A.brushK / 300); break;
            case Tool::Paint: {
                float k = std::min(1.0f, 2 * f * dt * A.brushK / 300);
                auto mix = [&](uint8_t c, float t) { return (uint8_t)std::max(0.0f, std::min(255.0f, c + (t * 255 - c) * k)); };
                g->setVertexColor(p.first, mix(v.r, A.paint[0]), mix(v.g, A.paint[1]), mix(v.b, A.paint[2]));
                continue;
            }
            default: break;
        }
        y = std::max(-32000.0f, std::min(32000.0f, y));
        g->setVertex(p.first, v.x, (int16_t)lrintf(y), v.z);
    }
    A.gpu.dirty = true;
}

// ------------------------------------------------------------ input handling in the viewport
static bool isBrush(Tool t) { return t == Tool::Raise || t == Tool::Lower || t == Tool::Smooth || t == Tool::Flatten || t == Tool::Paint || t == Tool::SolidAdd || t == Tool::SolidRemove; }

// ---- collision tools
static bool rayTri(V3 o, V3 d, const float* a, const float* b, const float* c, float& tOut) {
    V3 p0 = {a[0], a[1], a[2]}, e1 = V3{b[0], b[1], b[2]} - p0, e2 = V3{c[0], c[1], c[2]} - p0;
    V3 pv = cross(d, e2); float det = dot(e1, pv); if (fabsf(det) < 1e-6f) return false;
    float inv = 1 / det; V3 tv = o - p0; float u = dot(tv, pv) * inv; if (u < 0 || u > 1) return false;
    V3 qv = cross(tv, e1); float v = dot(d, qv) * inv; if (v < 0 || u + v > 1) return false;
    float t = dot(e2, qv) * inv; if (t <= 0) return false; tOut = t; return true;
}
static void pickCorner(float sx, float sy) {
    Collision* K = curColl(); A.cornerTri = -1; if (!K) return;
    float bd = 30 * A.scale;
    for (size_t i = 0; i < K->tris.size(); i++) for (int v = 0; v < 3; v++) {
        float px, py; const float* p = K->tris[i].v[v];
        if (!project({p[0], p[1], p[2]}, px, py)) continue;
        float d = hypotf(px - sx, py - sy); if (d < bd) { bd = d; A.cornerTri = (int)i; A.cornerV = v; }
    }
}
static void pickWallEnd(float sx, float sy) {
    Collision* K = curColl(); A.wallSel = -1; if (!K) return;
    float bd = 30 * A.scale;
    for (size_t i = 0; i < K->walls.size(); i++) for (int e = 0; e < 2; e++) {
        float px, py; const CollWall& w = K->walls[i];
        if (!project({e ? w.x1 : w.x0, 0, e ? w.z1 : w.z0}, px, py)) continue;
        float d = hypotf(px - sx, py - sy); if (d < bd) { bd = d; A.wallSel = (int)i; A.wallEnd = e; }
    }
}
static int pickWall(float sx, float sy) {
    Collision* K = curColl(); if (!K) return -1;
    int best = -1; float bd = 20 * A.scale;
    for (size_t i = 0; i < K->walls.size(); i++) {
        const CollWall& w = K->walls[i]; float ax, ay, bx, by;
        if (!project({w.x0, 0, w.z0}, ax, ay) || !project({w.x1, 0, w.z1}, bx, by)) continue;
        float vx = bx - ax, vy = by - ay, l2 = vx * vx + vy * vy; float t = l2 > 0 ? std::max(0.0f, std::min(1.0f, ((sx - ax) * vx + (sy - ay) * vy) / l2)) : 0;
        float d = hypotf(ax + vx * t - sx, ay + vy * t - sy); if (d < bd) { bd = d; best = (int)i; }
    }
    return best;
}
static void moveCorner(float x, float y, float z) {
    Collision* K = curColl(); if (!K || A.cornerTri < 0) return;
    float ox = K->tris[A.cornerTri].v[A.cornerV][0], oy = K->tris[A.cornerTri].v[A.cornerV][1], oz = K->tris[A.cornerTri].v[A.cornerV][2];
    for (auto& t : K->tris) for (int v = 0; v < 3; v++)
        if ((A.weld && fabsf(t.v[v][0] - ox) < 0.5f && fabsf(t.v[v][1] - oy) < 0.5f && fabsf(t.v[v][2] - oz) < 0.5f) || (&t == &K->tris[A.cornerTri] && v == A.cornerV)) { t.v[v][0] = x; t.v[v][1] = y; t.v[v][2] = z; }
}
static void moveWallEnd(float x, float z) {
    Collision* K = curColl(); if (!K || A.wallSel < 0) return;
    CollWall& s = K->walls[A.wallSel]; float ox = A.wallEnd ? s.x1 : s.x0, oz = A.wallEnd ? s.z1 : s.z0;
    for (auto& w : K->walls) {
        if (fabsf(w.x0 - ox) < 0.5f && fabsf(w.z0 - oz) < 0.5f && (A.weld || &w == &s)) { w.x0 = x; w.z0 = z; }
        if (fabsf(w.x1 - ox) < 0.5f && fabsf(w.z1 - oz) < 0.5f && (A.weld || &w == &s)) { w.x1 = x; w.z1 = z; }
    }
}
static void solidBrush() {
    Collision* K = curColl(); Geometry* g = curGeo(); if (!K || !g || !A.brushHitValid) return;
    float r = A.brushR; V3 h = A.brushHit;
    if (A.tool == Tool::SolidRemove) {
        size_t before = K->tris.size();
        K->tris.erase(std::remove_if(K->tris.begin(), K->tris.end(), [&](const CollTri& t) {
            float cx = (t.v[0][0] + t.v[1][0] + t.v[2][0]) / 3, cz = (t.v[0][2] + t.v[1][2] + t.v[2][2]) / 3;
            return hypotf(cx - h.x, cz - h.z) < r; }), K->tris.end());
        if (K->tris.size() != before) A.cornerTri = -1;
        return;
    }
    std::set<std::array<int, 9>> have;
    auto key = [](const CollTri& t) { std::array<std::array<int, 3>, 3> v; for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) v[i][k] = (int)lrintf(t.v[i][k]); std::sort(v.begin(), v.end()); std::array<int, 9> o; for (int i = 0; i < 9; i++) o[i] = v[i / 3][i % 3]; return o; };
    for (auto& t : K->tris) have.insert(key(t));
    for (auto& gt : g->tris) {
        const GeoVtx &a = g->verts[gt.v[0]], &b = g->verts[gt.v[1]], &c = g->verts[gt.v[2]];
        float cx = (a.x + b.x + c.x) / 3.0f, cz = (a.z + b.z + c.z) / 3.0f;
        if (hypotf(cx - h.x, cz - h.z) >= r) continue;
        V3 e1 = {(float)(b.x - a.x), (float)(b.y - a.y), (float)(b.z - a.z)}, e2 = {(float)(c.x - a.x), (float)(c.y - a.y), (float)(c.z - a.z)};
        V3 n = cross(e1, e2); if (dot(n, n) < 100.0f) continue;   // skip slivers
        CollTri t = {{{(float)a.x, (float)a.y, (float)a.z}, {(float)b.x, (float)b.y, (float)b.z}, {(float)c.x, (float)c.y, (float)c.z}}};
        if (have.insert(key(t)).second) K->tris.push_back(t);
    }
}
static void orbit(float dx, float dy) {
    if (A.topView) { float k = A.dist / std::max(1, A.vh) * 1.0f; V3 r = {cosf(A.yaw), 0, -sinf(A.yaw)}, f = {-sinf(A.yaw), 0, -cosf(A.yaw)}; A.target = A.target - r * (dx * k) + f * (dy * k); return; }
    A.yaw -= dx * 0.008f; A.pitch = std::max(0.08f, std::min(1.55f, A.pitch + dy * 0.008f));
}
static void pan(float dx, float dy) {
    float k = A.dist / std::max(1, A.vh) * 1.0f;
    V3 r = {cosf(A.yaw), 0, -sinf(A.yaw)}, f = {-sinf(A.yaw), 0, -cosf(A.yaw)};
    A.target = A.target - r * (dx * k) + f * (dy * k);
}
static void pointerDown(float x, float y) {
    A.dragging = true; A.lastX = x; A.lastY = y;
    if (!A.loaded || A.tool == Tool::Camera) return;
    if (!A.editOn) {  // view mode: a tap only selects; dragging moves the camera
        if (A.mode == Mode::Objects) { int i = pickObject(x, y); if (i >= 0) A.objSel = i; }
        else if (A.mode == Mode::Terrain) { int i = pickVertex(x, y); if (i >= 0) A.vtxSel = i; }
        else { int keepT = A.cornerTri, keepV = A.cornerV; if (A.tool == Tool::WallPoint) { int kw = A.wallSel, ke = A.wallEnd; pickWallEnd(x, y); if (A.wallSel < 0) { A.wallSel = kw; A.wallEnd = ke; } } else { pickCorner(x, y); if (A.cornerTri < 0) { A.cornerTri = keepT; A.cornerV = keepV; } } }
        return;
    }
    V3 o, d; screenRay(x, y, o, d);
    if (A.mode == Mode::Objects) {
        ObjList* L = curList(); if (!L) return;
        if (A.tool == Tool::Add) {
            V3 h; if (!rayPlaneY(o, d, 0, h)) return;
            Undo u = beginObjEdit(); Obj ob; ob.x = (int16_t)lrintf(h.x); ob.z = (int16_t)lrintf(h.z); ob.type = (int16_t)A.addType;
            ob.angle = A.objSel >= 0 ? L->objs[A.objSel].angle : 0;
            int at = A.objSel >= 0 ? A.objSel + 1 : (int)L->objs.size();
            L->objs.insert(L->objs.begin() + at, ob); A.objSel = at; endObjEdit(u);
            A.dragging = false; return;
        }
        A.objSel = pickObject(x, y);
        if (A.objSel >= 0) { A.pending = beginObjEdit(); A.strokeActive = true; }
    } else if (A.mode == Mode::Collision) {
        Collision* K = curColl(); if (!K) return;
        A.pending = beginCollEdit(); A.strokeActive = true;
        if (A.tool == Tool::Corner) pickCorner(x, y);
        else if (A.tool == Tool::WallPoint) pickWallEnd(x, y);
        else if (A.tool == Tool::WallDraw) { V3 h; if (rayPlaneY(o, d, 0, h)) { A.drawingWall = true; A.wallA = A.wallB = h; } }
        else if (A.tool == Tool::CollDelete) {
            int wi = A.showWalls ? pickWall(x, y) : -1;
            if (wi >= 0) { K->walls.erase(K->walls.begin() + wi); A.wallSel = -1; }
            else if (A.showTris) {
                int best = -1; float bt = 1e30f, t;
                for (size_t i = 0; i < K->tris.size(); i++) if (rayTri(o, d, K->tris[i].v[0], K->tris[i].v[1], K->tris[i].v[2], t) && t < bt) { bt = t; best = (int)i; }
                if (best >= 0) { K->tris.erase(K->tris.begin() + best); A.cornerTri = -1; }
            }
        } else if (isBrush(A.tool)) { A.brushHitValid = rayTerrain(o, d, A.brushHit); solidBrush(); }
    } else {
        Geometry* g = curGeo(); if (!g) return;
        if (A.tool == Tool::Select) {
            A.vtxSel = pickVertex(x, y);
            if (A.vtxSel >= 0) { A.pending = Undo(); A.pending.terrain = true; A.pending.course = A.course; A.pending.p2 = (g == &A.proj.courses[A.course].geo2p); A.pending.vBefore = g->verts; A.strokeActive = true; }
        } else if (isBrush(A.tool)) {
            A.brushHitValid = rayTerrain(o, d, A.brushHit);
            A.flattenY = A.brushHit.y;
            A.pending = Undo(); A.pending.terrain = true; A.pending.course = A.course; A.pending.p2 = (g == &A.proj.courses[A.course].geo2p); A.pending.vBefore = g->verts; A.strokeActive = true;
        }
    }
}
static void pointerMove(float x, float y, bool rightOrCam, bool middle) {
    float dx = x - A.lastX, dy = y - A.lastY; A.lastX = x; A.lastY = y;
    if (!A.dragging) {
        if (A.loaded && (A.mode == Mode::Terrain || A.mode == Mode::Collision) && isBrush(A.tool)) { V3 o, d; screenRay(x, y, o, d); A.brushHitValid = rayTerrain(o, d, A.brushHit); }
        return;
    }
    if (middle) { pan(dx, dy); return; }
    if (rightOrCam || A.tool == Tool::Camera) { orbit(dx, dy); return; }   // turn / tilt the view
    if (!A.loaded || !A.editOn || (!A.strokeActive && A.mode == Mode::Objects && A.objSel < 0)) { pan(dx, dy); return; }   // one finger moves the map
    V3 o, d; screenRay(x, y, o, d);
    if (A.mode == Mode::Objects) {
        ObjList* L = curList(); if (!L || A.objSel < 0) { pan(dx, dy); return; }
        Obj& ob = L->objs[A.objSel];
        if (A.tool == Tool::Rotate) { int a = (ob.angle + (int)lrintf(dx * 0.6f)) % 360; if (a < 0) a += 360; ob.angle = (int16_t)a; }
        else { V3 h; if (rayPlaneY(o, d, 0, h)) { ob.x = (int16_t)std::max(-32000.0f, std::min(32000.0f, h.x)); ob.z = (int16_t)std::max(-32000.0f, std::min(32000.0f, h.z)); } }
        L->dirty = true;
    } else if (A.mode == Mode::Collision) {
        Collision* K = curColl(); if (!K) return;
        if (A.tool == Tool::Corner) {
            if (A.cornerTri < 0) { pan(dx, dy); return; }
            float* p = K->tris[A.cornerTri].v[A.cornerV];
            float k = A.dist / std::max(1, A.vh) * 1.2f;
            moveCorner(p[0], std::max(-32000.0f, std::min(32000.0f, roundf(p[1] - dy * k))), p[2]);
        } else if (A.tool == Tool::WallPoint) {
            if (A.wallSel < 0) { pan(dx, dy); return; }
            V3 h; if (rayPlaneY(o, d, 0, h)) moveWallEnd(roundf(h.x), roundf(h.z));
        } else if (A.tool == Tool::WallDraw) { V3 h; if (A.drawingWall && rayPlaneY(o, d, 0, h)) A.wallB = h; }
        else if (isBrush(A.tool)) { A.brushHitValid = rayTerrain(o, d, A.brushHit); solidBrush(); }
        else pan(dx, dy);
    } else {
        Geometry* g = curGeo(); if (!g) return;
        if (A.tool == Tool::Select) {
            if (A.vtxSel < 0) { pan(dx, dy); return; }
            float k = A.dist / std::max(1, A.vh) * 1.2f;
            int ny = (int)lrintf(g->verts[A.vtxSel].y - dy * k);
            ny = std::max(-32000, std::min(32000, ny));
            for (uint32_t i : weldOf(g, A.vtxSel)) g->setVertex(i, g->verts[i].x, (int16_t)ny, g->verts[i].z);
            A.gpu.dirty = true;
        } else if (isBrush(A.tool)) { A.brushHitValid = rayTerrain(o, d, A.brushHit); }
    }
}
static void pointerUp() {
    A.dragging = false;
    if (A.strokeActive) {
        A.strokeActive = false;
        if (A.pending.coll >= 0) {
            if (A.drawingWall) {
                A.drawingWall = false;
                Collision* K = curColl();
                if (K && hypotf(A.wallB.x - A.wallA.x, A.wallB.z - A.wallA.z) > 30) {
                    if (K->walls.size() >= 255) setStatus("A course can have at most 255 walls.");
                    else { K->walls.push_back({roundf(A.wallA.x), roundf(A.wallA.z), roundf(A.wallB.x), roundf(A.wallB.z)}); A.wallSel = (int)K->walls.size() - 1; A.wallEnd = 1; }
                }
            }
            endCollEdit(A.pending); A.pending = Undo();
        } else if (A.pending.terrain) {
            Geometry& g = A.pending.p2 ? A.proj.courses[A.pending.course].geo2p : A.proj.courses[A.pending.course].geo1p;
            A.pending.vAfter = g.verts;
            bool changed = false; for (size_t i = 0; i < g.verts.size() && !changed; i++) changed = memcmp(&g.verts[i], &A.pending.vBefore[i], sizeof(GeoVtx)) != 0;
            if (changed) pushUndo(A.pending);
        } else {
            ObjList* L = curList();
            if (L) { A.pending.after = L->objs; bool changed = A.pending.after.size() != A.pending.before.size() || memcmp(A.pending.after.data(), A.pending.before.data(), A.pending.after.size() * sizeof(Obj)); if (changed) pushUndo(A.pending); }
        }
    }
}

// ------------------------------------------------------------ rendering of markers
static void pushBox(std::vector<RV>& v, V3 c, float hw, float h, uint32_t col) {
    uint8_t r = col >> 24, g = col >> 16, b = col >> 8;
    V3 p[8] = {{c.x - hw, c.y, c.z - hw}, {c.x + hw, c.y, c.z - hw}, {c.x + hw, c.y, c.z + hw}, {c.x - hw, c.y, c.z + hw},
               {c.x - hw, c.y + h, c.z - hw}, {c.x + hw, c.y + h, c.z - hw}, {c.x + hw, c.y + h, c.z + hw}, {c.x - hw, c.y + h, c.z + hw}};
    int f[6][4] = {{0, 1, 2, 3}, {4, 7, 6, 5}, {0, 4, 5, 1}, {1, 5, 6, 2}, {2, 6, 7, 3}, {3, 7, 4, 0}};
    float sh[6] = {0.5f, 1.0f, 0.8f, 0.7f, 0.85f, 0.65f};
    for (int i = 0; i < 6; i++) {
        int idx[6] = {f[i][0], f[i][1], f[i][2], f[i][0], f[i][2], f[i][3]};
        for (int k : idx) v.push_back({p[k].x, p[k].y, p[k].z, 0, 0, (uint8_t)(r * sh[i]), (uint8_t)(g * sh[i]), (uint8_t)(b * sh[i]), 255});
    }
}
static void pushLine(std::vector<RV>& v, V3 a, V3 b, uint32_t col) {
    v.push_back({a.x, a.y, a.z, 0, 0, (uint8_t)(col >> 24), (uint8_t)(col >> 16), (uint8_t)(col >> 8), (uint8_t)col});
    v.push_back({b.x, b.y, b.z, 0, 0, (uint8_t)(col >> 24), (uint8_t)(col >> 16), (uint8_t)(col >> 8), (uint8_t)col});
}

static void renderScene() {
    glViewport(0, 0, A.vw, A.vh);
    glClearColor(0.02f, 0.03f, 0.08f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (!A.loaded) return;
    if (A.gpu.dirty || A.gpu.src != curGeo()) uploadGeometry();
    updateMatrices();
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDisable(GL_CULL_FACE);
    glUseProgram(A.prog.id); glUniformMatrix4fv(A.prog.uMvp, 1, GL_FALSE, A.vp.m); glUniform1i(A.prog.uTex, 0);
    glUniform4f(A.prog.uTint, 1, 1, 1, 1); glActiveTexture(GL_TEXTURE0);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    for (auto& b : A.gpu.batches) {
        bool t = b.tex >= 0 && b.tex < (int)A.gpu.texIds.size();
        glBindTexture(GL_TEXTURE_2D, t ? A.gpu.texIds[b.tex] : A.whiteTex);
        glUniform1f(A.prog.uUseTex, t ? 1.0f : 0.0f);
        drawArrays(A.prog, A.gpu.vbo, GL_TRIANGLES, b.first, b.count);
    }
    glBindTexture(GL_TEXTURE_2D, A.whiteTex); glUniform1f(A.prog.uUseTex, 0);
    std::vector<RV> tri, lines;
    float waterY = 0;
    if (A.mode == Mode::Waves && A.proj.waves.valid && A.proj.waves.tideCourse == A.course)
        waterY = A.previewLap == 2 ? A.proj.waves.tideLap2 : A.previewLap == 3 ? A.proj.waves.tideLap3 : 0;
    if (A.showWater && A.mode == Mode::Waves && A.proj.waves.valid) {
        // animated preview: amplitude follows the course's 1-player wave strength
        float amp = A.proj.waves.level1p[A.course] * 2.2f + A.proj.waves.swell * 0.25f;
        float t = A.previewWaves ? A.waveTime : 0;
        const int N = 96; float ext = 24000, cx = A.target.x, cz = A.target.z, step = ext * 2 / N;
        std::vector<RV> w; w.reserve(N * N * 6);
        auto h = [&](float x, float z) { return waterY + amp * (sinf(x * 0.0011f + t * 1.1f) * 0.6f + sinf(z * 0.0016f - t * 0.9f) * 0.5f + sinf((x - z) * 0.0031f + t * 1.7f) * 0.3f); };
        for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) {
            float x0 = cx - ext + i * step, z0 = cz - ext + j * step, x1 = x0 + step, z1 = z0 + step;
            float hs[4] = {h(x0, z0), h(x1, z0), h(x1, z1), h(x0, z1)};
            auto v = [&](float x, float z, float y) { float k = std::max(0.0f, std::min(1.0f, 0.5f + (y - waterY) / std::max(1.0f, amp * 2.5f))); return RV{x, y, z, 0, 0, (uint8_t)(30 + 150 * k), (uint8_t)(110 + 120 * k), (uint8_t)(185 + 60 * k), 150}; };
            RV a = v(x0, z0, hs[0]), b = v(x1, z0, hs[1]), c = v(x1, z1, hs[2]), d = v(x0, z1, hs[3]);
            w.push_back(a); w.push_back(b); w.push_back(c); w.push_back(a); w.push_back(c); w.push_back(d);
        }
        glBindBuffer(GL_ARRAY_BUFFER, A.dynVbo); glBufferData(GL_ARRAY_BUFFER, w.size() * sizeof(RV), w.data(), GL_STREAM_DRAW);
        glDepthMask(GL_FALSE); drawArrays(A.prog, A.dynVbo, GL_TRIANGLES, 0, (int)w.size()); glDepthMask(GL_TRUE);
    } else if (A.showWater) {
        float s = 40000; uint8_t wr = 40, wg = 120, wb = 190, wa = 120;
        RV q[6] = {{-s, waterY, -s, 0, 0, wr, wg, wb, wa}, {s, waterY, -s, 0, 0, wr, wg, wb, wa}, {s, waterY, s, 0, 0, wr, wg, wb, wa}, {-s, waterY, -s, 0, 0, wr, wg, wb, wa}, {s, waterY, s, 0, 0, wr, wg, wb, wa}, {-s, waterY, s, 0, 0, wr, wg, wb, wa}};
        std::vector<RV> w(q, q + 6);
        glBindBuffer(GL_ARRAY_BUFFER, A.dynVbo); glBufferData(GL_ARRAY_BUFFER, w.size() * sizeof(RV), w.data(), GL_STREAM_DRAW);
        glDepthMask(GL_FALSE); drawArrays(A.prog, A.dynVbo, GL_TRIANGLES, 0, 6); glDepthMask(GL_TRUE);
    }
    float sz = std::max(30.0f, A.dist / 220);
    auto drawList = [&](const ObjList& L, bool active) {
        V3 prev = {0, 0, 0}; bool havePrev = false;
        for (size_t i = 0; i < L.objs.size(); i++) {
            const Obj& o = L.objs[i]; ObjTypeInfo ti = objTypeInfo(o.type);
            uint32_t col = active ? ti.rgba : 0x707070FF;
            bool sel = active && (int)i == A.objSel;
            V3 c = {(float)o.x, 0, (float)o.z};
            if (!A.topView || !active) {
                if (sel) pushBox(tri, c, sz * 1.6f, sz * 7, 0xFFFFFFFF);
                pushBox(tri, c, sz, sz * (o.type == 3 ? 8 : 5), col);
                float a = o.angle * 3.14159265f / 180;
                V3 dir = {sinf(a), 0, cosf(a)};
                pushLine(lines, c + V3{0, sz * 5, 0}, c + V3{0, sz * 5, 0} + dir * (sz * 6), active ? 0xFFFFFFFF : 0x909090FF);
            }
            if (A.showRoute && active) { if (havePrev) pushLine(lines, prev + V3{0, 10, 0}, c + V3{0, 10, 0}, 0xFFFFFF90); prev = c; havePrev = true; }
        }
    };
    if (A.mode == Mode::Objects || true) {
        if (A.showOtherLists) for (int li : A.proj.courses[A.course].lists) if (li != A.listSel) drawList(A.proj.lists[li], false);
        if (ObjList* L = curList()) drawList(*L, true);
    }
    if (A.mode == Mode::Collision || A.showCollAlways) {
        if (Collision* K = curColl()) {
            std::vector<RV> ct;
            if (A.showTris) for (size_t i = 0; i < K->tris.size(); i++) {
                const CollTri& t = K->tris[i];
                for (int v = 0; v < 3; v++) { ct.push_back({t.v[v][0], t.v[v][1] + 4, t.v[v][2], 0, 0, 230, 40, 40, 110}); }
                for (int v = 0; v < 3; v++) { const float *a = t.v[v], *b = t.v[(v + 1) % 3]; pushLine(lines, {a[0], a[1] + 4, a[2]}, {b[0], b[1] + 4, b[2]}, 0xFF6060FF); }
            }
            if (A.showWalls) for (size_t i = 0; i < K->walls.size(); i++) {
                const CollWall& w = K->walls[i]; float h0 = -40, h1 = 260;
                bool sel = (int)i == A.wallSel && A.tool == Tool::WallPoint;
                uint8_t r = sel ? 255 : 255, gg = sel ? 255 : 150, b = sel ? 255 : 30;
                RV q[6] = {{w.x0, h0, w.z0, 0, 0, r, gg, b, 120}, {w.x1, h0, w.z1, 0, 0, r, gg, b, 120}, {w.x1, h1, w.z1, 0, 0, r, gg, b, 120},
                           {w.x0, h0, w.z0, 0, 0, r, gg, b, 120}, {w.x1, h1, w.z1, 0, 0, r, gg, b, 120}, {w.x0, h1, w.z0, 0, 0, r, gg, b, 120}};
                ct.insert(ct.end(), q, q + 6);
                float mx = (w.x0 + w.x1) / 2, mz = (w.z0 + w.z1) / 2, dx = w.x1 - w.x0, dz = w.z1 - w.z0, l = hypotf(dx, dz);
                if (l > 0) pushLine(lines, {mx, 100, mz}, {mx - dz / l * 120, 100, mz + dx / l * 120}, 0x40FFFFFF);  // points to open water
                pushLine(lines, {w.x0, h1, w.z0}, {w.x1, h1, w.z1}, 0xFFC040FF);
            }
            if (A.drawingWall) pushLine(lines, {A.wallA.x, 100, A.wallA.z}, {A.wallB.x, 100, A.wallB.z}, 0xFFFFFFFF);
            if (A.cornerTri >= 0 && A.cornerTri < (int)K->tris.size()) { const float* p = K->tris[A.cornerTri].v[A.cornerV]; pushBox(tri, {p[0], p[1] - sz, p[2]}, sz * 0.8f, sz * 2, 0xFF40FFFF); }
            if (A.wallSel >= 0 && A.wallSel < (int)K->walls.size()) { const CollWall& w = K->walls[A.wallSel]; pushBox(tri, {A.wallEnd ? w.x1 : w.x0, 0, A.wallEnd ? w.z1 : w.z0}, sz * 0.8f, sz * 4, 0xFF40FFFF); }
            if (!ct.empty()) {
                glDepthMask(GL_FALSE);
                glBindBuffer(GL_ARRAY_BUFFER, A.dynVbo); glBufferData(GL_ARRAY_BUFFER, ct.size() * sizeof(RV), ct.data(), GL_STREAM_DRAW);
                drawArrays(A.prog, A.dynVbo, GL_TRIANGLES, 0, (int)ct.size());
                glDepthMask(GL_TRUE);
            }
        }
        if (A.mode == Mode::Collision && isBrush(A.tool) && A.brushHitValid)
            for (int i = 0; i < 48; i++) { float a0 = i / 48.0f * 6.2832f, a1 = (i + 1) / 48.0f * 6.2832f;
                pushLine(lines, A.brushHit + V3{cosf(a0) * A.brushR, 20, sinf(a0) * A.brushR}, A.brushHit + V3{cosf(a1) * A.brushR, 20, sinf(a1) * A.brushR}, A.tool == Tool::SolidAdd ? 0x60FF60FF : 0xFF6060FF); }
    }
    if (A.mode == Mode::Terrain) {
        Geometry* g = curGeo();
        if (g && A.vtxSel >= 0 && A.vtxSel < (int)g->verts.size()) { const GeoVtx& v = g->verts[A.vtxSel]; pushBox(tri, {(float)v.x, (float)v.y - sz, (float)v.z}, sz * 0.8f, sz * 2, 0xFF40FFFF); }
        if (isBrush(A.tool) && A.brushHitValid) {
            for (int i = 0; i < 48; i++) {
                float a0 = i / 48.0f * 6.2832f, a1 = (i + 1) / 48.0f * 6.2832f;
                pushLine(lines, A.brushHit + V3{cosf(a0) * A.brushR, 20, sinf(a0) * A.brushR}, A.brushHit + V3{cosf(a1) * A.brushR, 20, sinf(a1) * A.brushR}, 0xFFFF00FF);
            }
        }
    }
    if (!tri.empty()) { glBindBuffer(GL_ARRAY_BUFFER, A.dynVbo); glBufferData(GL_ARRAY_BUFFER, tri.size() * sizeof(RV), tri.data(), GL_STREAM_DRAW); drawArrays(A.prog, A.dynVbo, GL_TRIANGLES, 0, (int)tri.size()); }
    if (!lines.empty()) { glDisable(GL_DEPTH_TEST); glBindBuffer(GL_ARRAY_BUFFER, A.dynVbo); glBufferData(GL_ARRAY_BUFFER, lines.size() * sizeof(RV), lines.data(), GL_STREAM_DRAW); drawArrays(A.prog, A.dynVbo, GL_LINES, 0, (int)lines.size()); glEnable(GL_DEPTH_TEST); }
    glDisableVertexAttribArray(0); glDisableVertexAttribArray(1); glDisableVertexAttribArray(2);
    glBindBuffer(GL_ARRAY_BUFFER, 0); glUseProgram(0); glDisable(GL_DEPTH_TEST);
}

// ------------------------------------------------------------ UI
static void sameLineIfFits(const char* nextLabel) {
    ImGui::SameLine();
    float w = ImGui::CalcTextSize(nextLabel).x + ImGui::GetStyle().FramePadding.x * 2;
    if (ImGui::GetContentRegionAvail().x < w) ImGui::NewLine();
}
static void toolButton(const char* label, Tool t) {
    bool dis = !A.editOn && t != Tool::Camera;
    bool on = A.tool == t && !dis;
    if (on) { ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1.0f, 0.54f, 0.12f, 1)); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.62f, 0.25f, 1)); ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.08f, 0.07f, 0.10f, 1)); }
    if (dis) ImGui::BeginDisabled();
    if (ImGui::Button(label)) A.tool = t;
    if (dis) ImGui::EndDisabled();
    if (on) ImGui::PopStyleColor(3);
}
static std::string listLabel(int li) {
    const ObjList& L = A.proj.lists[li];
    std::string s = L.usedBy.empty() ? "Layout" : L.usedBy[0];
    if (L.usedBy.size() > 1) s += " +" + std::to_string(L.usedBy.size() - 1);
    s += " (" + std::to_string(L.objs.size()) + ")";
    if (L.dirty) s += " *";
    return s + "##" + std::to_string(li);
}

static void drawUI() {
    ImGuiIO& io = ImGui::GetIO();
    float s = A.scale;
    // ---- toolbar across the top (same layout as the Mission: Impossible editor)
    const ImVec4 ORANGE(1.0f, 0.54f, 0.12f, 1.0f), ORANGE_H(1.0f, 0.62f, 0.25f, 1.0f), DARKTXT(0.08f, 0.07f, 0.10f, 1.0f);
    static float tbAvail = 0; bool firstPill = true;
    auto pill = [&](const char* label, bool on, bool enabled = true) -> bool {
        float w = ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2;
        if (!firstPill) { ImGui::SameLine(); if (ImGui::GetContentRegionAvail().x < w) ImGui::NewLine(); }
        firstPill = false;
        if (on) { ImGui::PushStyleColor(ImGuiCol_Button, ORANGE); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ORANGE_H); ImGui::PushStyleColor(ImGuiCol_ButtonActive, ORANGE); ImGui::PushStyleColor(ImGuiCol_Text, DARKTXT); }
        if (!enabled) ImGui::BeginDisabled();
        bool r = ImGui::Button(label);
        if (!enabled) ImGui::EndDisabled();
        if (on) ImGui::PopStyleColor(4);
        return r;
    };
    (void)tbAvail;
    static float barH = 0;
    if (barH <= 0) barH = ImGui::GetFrameHeight() + ImGui::GetStyle().WindowPadding.y * 2;
    ImGui::SetNextWindowPos(ImVec2(0, 0)); ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, barH));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.055f, 0.08f, 0.19f, 1.0f));
    ImGui::Begin("toolbar", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleColor();
    if (A.loaded) {
        ImGui::SetNextItemWidth(200 * s);
        if (ImGui::BeginCombo("##course", kCourseNames[A.course])) {
            for (int c = 0; c < NUM_COURSES; c++) if (ImGui::Selectable(kCourseNames[c], c == A.course)) selectCourse(c);
            ImGui::EndCombo();
        }
        firstPill = false;
        if (pill("Objects", A.mode == Mode::Objects)) { A.mode = Mode::Objects; A.tool = Tool::Select; }
        if (pill("Terrain", A.mode == Mode::Terrain)) { A.mode = Mode::Terrain; A.tool = Tool::Select; }
        if (pill("Collision", A.mode == Mode::Collision)) { A.mode = Mode::Collision; A.tool = Tool::Corner; }
        if (pill("Waves", A.mode == Mode::Waves)) { A.mode = Mode::Waves; A.tool = Tool::Camera; }
        if (pill("Fit", false)) frameCourse();
        if (pill("Edit", A.editOn)) { A.editOn = !A.editOn; if (A.strokeActive) { A.strokeActive = false; A.dragging = false; } }
        if (pill("3D", !A.topView)) A.topView = !A.topView;
        if (pill("Water", A.showWater)) A.showWater = !A.showWater;
        if (pill("Undo", false, !A.undo.empty())) doUndo(false);
        if (pill("Redo", false, !A.redo.empty())) doUndo(true);
        if (pill("Save ROM", false)) doSave();
    }
    if (pill("Open ROM", !A.loaded)) platform::openRom([](std::vector<uint8_t> d, std::string n) { loadRomBytes(std::move(d), n); });
    if (pill("Panel", A.panelOpen)) A.panelOpen = !A.panelOpen;
    if (pill("Help", false)) A.showHelp = true;
    if (pill("Exit", false)) { SDL_Event q; q.type = SDL_QUIT; SDL_PushEvent(&q); }
    barH = ImGui::GetCursorPosY() - ImGui::GetStyle().ItemSpacing.y + ImGui::GetStyle().WindowPadding.y;  // grows to two rows on narrow screens
    ImGui::End();
    // ---- side panel on the right
    float pw = 0;
    if (A.panelOpen || !A.loaded) {
        pw = std::min(io.DisplaySize.x * 0.40f, 460.0f * s);
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - pw, barH)); ImGui::SetNextWindowSize(ImVec2(pw, io.DisplaySize.y - barH));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.045f, 0.06f, 0.14f, 1.0f));
        ImGui::Begin("Editor", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar);
        ImGui::PopStyleColor();
        if (!A.loaded) {
            ImGui::TextWrapped("Wave Race 64 Map Editor");
            ImGui::Separator();
            ImGui::TextWrapped("Open your own Wave Race 64 (USA) v1.1 ROM (.z64, .n64 or .v64). The editor changes a copy in memory; nothing is written until you press Save ROM.");
            if (ImGui::Button("Open ROM", ImVec2(-1, 0))) platform::openRom([](std::vector<uint8_t> d, std::string n) { loadRomBytes(std::move(d), n); });
        } else {
            {
                const char* mname = A.mode == Mode::Objects ? "Course objects" : A.mode == Mode::Terrain ? "Terrain" : A.mode == Mode::Waves ? "Waves" : "Collision";
                ImGui::PushFont(gBigFont); ImGui::Text("%s: %s", kCourseNames[A.course], mname); ImGui::PopFont();
                Course& C0 = A.proj.courses[A.course]; Geometry* g0 = curGeo(); Collision* k0 = curColl();
                size_t nobj = curList() ? curList()->objs.size() : 0;
                ImGui::TextDisabled("%zu layouts  -  %zu model triangles", C0.lists.size(), g0 ? g0->tris.size() : (size_t)0);
                auto stat = [&](size_t v, const char* lbl) { ImGui::BeginGroup(); ImGui::PushFont(gBigFont); ImGui::TextColored(ImVec4(1.0f, 0.54f, 0.12f, 1), "%zu", v); ImGui::PopFont(); ImGui::TextDisabled("%s", lbl); ImGui::EndGroup(); ImGui::SameLine(0, 28 * A.scale); };
                stat(nobj, "objects"); stat(k0 ? k0->tris.size() : 0, "ground"); stat(k0 ? k0->walls.size() : 0, "walls"); ImGui::NewLine();
                if (!A.editOn) {
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.08f, 0.10f, 0.22f, 1));
                    ImGui::BeginChild("editnote", ImVec2(0, ImGui::GetTextLineHeightWithSpacing() * 3.2f), ImGuiChildFlags_Borders);
                    ImGui::TextWrapped("Viewing: drag to move around the map, tap to see details. Turn on Edit to move, add or change things.");
                    ImGui::EndChild(); ImGui::PopStyleColor();
                }
                ImGui::Separator();
            }
            {
                if (A.mode == Mode::Objects) {
                    Course& C = A.proj.courses[A.course];
                    ImGui::TextDisabled("Layout");
                    ImGui::SetNextItemWidth(-1);
                    if (ImGui::BeginCombo("##layout", A.listSel >= 0 ? listLabel(A.listSel).c_str() : "-")) {
                        for (int li : C.lists) if (ImGui::Selectable(listLabel(li).c_str(), li == A.listSel)) { A.listSel = li; A.objSel = -1; }
                        ImGui::EndCombo();
                    }
                    ObjList* L = curList();
                    if (L && L->usedBy.size() > 1 && ImGui::IsItemHovered()) {}
                    if (L) { std::string u = "Used by: "; for (size_t i = 0; i < L->usedBy.size(); i++) u += (i ? ", " : "") + L->usedBy[i]; ImGui::TextWrapped("%s", u.c_str()); }
                    toolButton("Select/Move", Tool::Select); sameLineIfFits("Rotate"); toolButton("Rotate", Tool::Rotate); sameLineIfFits("Add"); toolButton("Add", Tool::Add); sameLineIfFits("Turn view"); toolButton("Turn view", Tool::Camera);
                    if (A.tool == Tool::Add) {
                        ImGui::SetNextItemWidth(-1);
                        if (ImGui::BeginCombo("##addtype", objTypeInfo(A.addType).name)) { for (int t = 0; t < NUM_OBJ_TYPES; t++) { char b[64]; snprintf(b, 64, "%d: %s", t, objTypeInfo(t).name); if (ImGui::Selectable(b, t == A.addType)) A.addType = t; } ImGui::EndCombo(); }
                        ImGui::TextWrapped("Tap the water to add after the selected object.");
                    }
                    ImGui::Checkbox("Route line", &A.showRoute); ImGui::SameLine(); ImGui::Checkbox("Other layouts", &A.showOtherLists);
                    if (L) {
                        ImGui::Separator();
                        if (A.objSel >= (int)L->objs.size()) A.objSel = -1;
                        if (A.objSel >= 0) {
                            static Undo propUndo; static bool propOpen = false;
                            std::vector<Obj> pre = L->objs;
                            auto track = [&]() { if (ImGui::IsItemActivated()) { propUndo = Undo(); propUndo.list = A.listSel; propUndo.before = pre; propOpen = true; } if (ImGui::IsItemDeactivated() && propOpen) { propOpen = false; ObjList* LL = curList(); if (LL && propUndo.list == A.listSel && (propUndo.before.size() != LL->objs.size() || memcmp(propUndo.before.data(), LL->objs.data(), LL->objs.size() * sizeof(Obj)))) endObjEdit(propUndo); } };
                            Obj& o = L->objs[A.objSel];
                            ImGui::Text("Object %d", A.objSel);
                            ImGui::BeginDisabled(!A.editOn);
                            int t = o.type; ImGui::SetNextItemWidth(-1);
                            if (ImGui::BeginCombo("##type", objTypeInfo(t).name)) { for (int k = 0; k < NUM_OBJ_TYPES; k++) { char b[64]; snprintf(b, 64, "%d: %s", k, objTypeInfo(k).name); if (ImGui::Selectable(b, k == t) && k != t) { Undo u = beginObjEdit(); L->objs[A.objSel].type = (int16_t)k; endObjEdit(u); } } ImGui::EndCombo(); }
                            int x = o.x, z = o.z, a = o.angle;
                            ImGui::SetNextItemWidth(-1); if (ImGui::DragInt("##x", &x, 5, -32000, 32000, "X %d")) { o.x = (int16_t)x; L->dirty = true; } track();
                            ImGui::SetNextItemWidth(-1); if (ImGui::DragInt("##z", &z, 5, -32000, 32000, "Z %d")) { o.z = (int16_t)z; L->dirty = true; } track();
                            ImGui::SetNextItemWidth(-1); if (ImGui::SliderInt("##a", &a, 0, 359, "Heading %d deg")) { o.angle = (int16_t)a; L->dirty = true; } track();
                            if (ImGui::Button("Duplicate")) { Undo u2 = beginObjEdit(); Obj c = o; c.x += 200; L->objs.insert(L->objs.begin() + A.objSel + 1, c); A.objSel++; endObjEdit(u2); }
                            ImGui::SameLine();
                            if (ImGui::Button("Delete") && L->objs.size() > 1) { Undo u2 = beginObjEdit(); L->objs.erase(L->objs.begin() + A.objSel); if (A.objSel >= (int)L->objs.size()) A.objSel--; endObjEdit(u2); }
                            ImGui::SameLine();
                            if (ImGui::Button("Up") && A.objSel > 0) { Undo u2 = beginObjEdit(); std::swap(L->objs[A.objSel], L->objs[A.objSel - 1]); A.objSel--; endObjEdit(u2); }
                            ImGui::SameLine();
                            if (ImGui::Button("Down") && A.objSel + 1 < (int)L->objs.size()) { Undo u2 = beginObjEdit(); std::swap(L->objs[A.objSel], L->objs[A.objSel + 1]); A.objSel++; endObjEdit(u2); }
                            ImGui::EndDisabled();
                        } else ImGui::TextWrapped("Tap an object in the view or pick one below.");
                        ImGui::Separator();
                        ImGui::BeginChild("objs", ImVec2(0, 0), ImGuiChildFlags_Borders);
                        for (size_t i = 0; i < L->objs.size(); i++) {
                            const Obj& o = L->objs[i]; ObjTypeInfo ti = objTypeInfo(o.type);
                            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(IM_COL32(ti.rgba >> 24, (ti.rgba >> 16) & 255, (ti.rgba >> 8) & 255, 255)));
                            char b[96]; snprintf(b, 96, "%2zu  %s  (%d, %d)", i, ti.name, o.x, o.z);
                            if (ImGui::Selectable(b, (int)i == A.objSel)) { A.objSel = (int)i; }
                            ImGui::PopStyleColor();
                        }
                        ImGui::EndChild();
                    }
                }
                if (A.mode == Mode::Terrain) {
                    Course& C = A.proj.courses[A.course];
                    if (A.course > 0 && !C.geo2p.tris.empty()) {
                        if (ImGui::RadioButton("1 player model", !A.use2p)) { A.use2p = false; A.vtxSel = -1; } ImGui::SameLine();
                        if (ImGui::RadioButton("2 player model", A.use2p)) { A.use2p = true; A.vtxSel = -1; }
                    }
                    toolButton("Vertex", Tool::Select); sameLineIfFits("Raise"); toolButton("Raise", Tool::Raise); sameLineIfFits("Lower"); toolButton("Lower", Tool::Lower); sameLineIfFits("Smooth"); toolButton("Smooth", Tool::Smooth);
                    toolButton("Flatten", Tool::Flatten); sameLineIfFits("Paint"); toolButton("Paint", Tool::Paint); sameLineIfFits("Turn view"); toolButton("Turn view", Tool::Camera);
                    if (isBrush(A.tool)) {
                        ImGui::SetNextItemWidth(-1); ImGui::SliderFloat("##r", &A.brushR, 100, 4000, "Radius %.0f");
                        ImGui::SetNextItemWidth(-1); ImGui::SliderFloat("##k", &A.brushK, 20, 2000, "Strength %.0f");
                        if (A.tool == Tool::Paint) ImGui::ColorEdit3("Colour", A.paint);
                    }
                    Geometry* g = curGeo();
                    if (A.tool == Tool::Select) {
                        ImGui::Checkbox("Move joined vertices together", &A.weld);
                        if (g && A.vtxSel >= 0 && A.vtxSel < (int)g->verts.size()) {
                            GeoVtx v = g->verts[A.vtxSel]; int p[3] = {v.x, v.y, v.z};
                            ImGui::Text("Vertex %d", A.vtxSel);
                            ImGui::BeginDisabled(!A.editOn);
                            ImGui::SetNextItemWidth(-1);
                            if (ImGui::DragInt3("##p", p, 5, -32000, 32000)) {
                                Undo u; u.terrain = true; u.course = A.course; u.p2 = A.use2p && A.course > 0 && !C.geo2p.tris.empty(); u.vBefore = g->verts;
                                for (uint32_t i : weldOf(g, A.vtxSel)) g->setVertex(i, (int16_t)p[0], (int16_t)p[1], (int16_t)p[2]);
                                u.vAfter = g->verts; pushUndo(u); A.gpu.dirty = true;
                            }
                            float col[3] = {v.r / 255.f, v.g / 255.f, v.b / 255.f};
                            if (ImGui::ColorEdit3("Vertex colour", col)) { for (uint32_t i : weldOf(g, A.vtxSel)) g->setVertexColor(i, (uint8_t)(col[0] * 255), (uint8_t)(col[1] * 255), (uint8_t)(col[2] * 255)); A.gpu.dirty = true; }
                            ImGui::EndDisabled();
                        } else ImGui::TextWrapped("Tap a vertex, then drag up or down to move it.");
                    }
                    if (g) ImGui::TextDisabled("%zu vertices, %zu triangles, %zu textures", g->verts.size(), g->tris.size(), g->textures.size());
                    ImGui::Separator();
                    ImGui::TextWrapped("This changes the model you see. To make riders feel the change, use Match terrain edits or Add ground on the Collision tab.");
                }
                if (A.mode == Mode::Collision) {
                    Course& C = A.proj.courses[A.course];
                    Collision* K = curColl();
                    if (C.colls.size() > 1) {
                        for (int ci : C.colls) { if (ImGui::RadioButton(A.proj.colls[ci].label.c_str(), A.collSel == ci)) { A.collSel = ci; A.cornerTri = -1; A.wallSel = -1; } ImGui::SameLine(); }
                        ImGui::NewLine();
                        ImGui::TextDisabled("Alternate data is used with the Alternate B layouts.");
                    }
                    if (K) {
                        ImGui::Checkbox("Ground", &A.showTris); ImGui::SameLine(); ImGui::Checkbox("Walls", &A.showWalls);
                        toolButton("Corner", Tool::Corner); sameLineIfFits("Wall point"); toolButton("Wall point", Tool::WallPoint); sameLineIfFits("Draw wall"); toolButton("Draw wall", Tool::WallDraw);
                        toolButton("Add ground", Tool::SolidAdd); sameLineIfFits("Remove ground"); toolButton("Remove ground", Tool::SolidRemove); sameLineIfFits("Delete"); toolButton("Delete", Tool::CollDelete); sameLineIfFits("Turn view"); toolButton("Turn view", Tool::Camera);
                        if (isBrush(A.tool)) { ImGui::SetNextItemWidth(-1); ImGui::SliderFloat("##cr", &A.brushR, 100, 4000, "Radius %.0f"); }
                        switch (A.tool) {
                            case Tool::Corner: ImGui::TextWrapped("Ground (red) is what riders ride up onto: beaches, slopes, ramps. Tap a corner and drag up or down."); break;
                            case Tool::WallPoint: ImGui::TextWrapped("Walls (orange) stop riders. Tap a wall end and drag it across the water."); break;
                            case Tool::WallDraw: ImGui::TextWrapped("Drag on the water to draw a wall. The short cyan line points to the open-water side."); break;
                            case Tool::SolidAdd: ImGui::TextWrapped("Brush over the course model to make its polygons into ground riders can ride on."); break;
                            case Tool::SolidRemove: ImGui::TextWrapped("Brush to remove ground triangles."); break;
                            case Tool::CollDelete: ImGui::TextWrapped("Tap a wall or ground triangle to delete it."); break;
                            default: break;
                        }
                        ImGui::Checkbox("Move joined points together", &A.weld);
                        ImGui::BeginDisabled(!A.editOn);
                        if (A.tool == Tool::Corner && A.cornerTri >= 0 && A.cornerTri < (int)K->tris.size()) {
                            float* p = K->tris[A.cornerTri].v[A.cornerV]; float q[3] = {p[0], p[1], p[2]};
                            ImGui::SetNextItemWidth(-1);
                            if (ImGui::DragFloat3("##cp", q, 5, -32000, 32000, "%.0f")) { Undo u = beginCollEdit(); moveCorner(q[0], q[1], q[2]); endCollEdit(u); }
                        }
                        if (A.tool == Tool::WallPoint && A.wallSel >= 0 && A.wallSel < (int)K->walls.size()) {
                            CollWall& w = K->walls[A.wallSel]; float q[4] = {w.x0, w.z0, w.x1, w.z1};
                            ImGui::SetNextItemWidth(-1);
                            if (ImGui::DragFloat4("##wp", q, 5, -32000, 32000, "%.0f")) { Undo u = beginCollEdit(); w = {q[0], q[1], q[2], q[3]}; endCollEdit(u); }
                            if (ImGui::Button("Flip open side")) { Undo u = beginCollEdit(); std::swap(w.x0, w.x1); std::swap(w.z0, w.z1); A.wallEnd ^= 1; endCollEdit(u); }
                        }
                        ImGui::Separator();
                        if (ImGui::Button("Match terrain edits", ImVec2(-1, 0))) {
                            Undo u = beginCollEdit();
                            int n = A.proj.collisionFollowTerrain(A.course, A.use2p && A.course > 0 && !C.geo2p.tris.empty());
                            endCollEdit(u);
                            setStatus(n ? std::to_string(n) + " ground corners moved to match the terrain." : "No ground corners sit on terrain points you changed.");
                        }
                        ImGui::TextDisabled("Moves ground corners that sit on terrain points you changed.");
                        ImGui::EndDisabled();
                        ImGui::TextDisabled("%zu ground triangles, %zu walls", K->tris.size(), K->walls.size());
                    } else ImGui::TextWrapped("No collision data found for this course.");
                }
                if (A.mode == Mode::Waves) {
                    WaveSettings& W = A.proj.waves; const WaveSettings& O0 = A.proj.wavesOrig;
                    if (!W.valid) ImGui::TextWrapped("The wave settings in this ROM don't look like the original game's, so they can't be edited.");
                    else {
                        static Undo wu; static bool wOpen = false;
                        WaveSettings pre = W;
                        auto track = [&]() {
                            if (ImGui::IsItemActivated()) { wu = Undo(); wu.waves = true; wu.wBefore2 = pre; wOpen = true; }
                            if (ImGui::IsItemDeactivated() && wOpen) { wOpen = false; wu.wAfter2 = A.proj.waves; A.proj.waves.dirty = true; pushUndo(wu); }
                        };
                        auto slider = [&](const char* id, const char* fmt, int16_t& v, int lo, int hi) {
                            int x = v; ImGui::SetNextItemWidth(-1);
                            if (ImGui::SliderInt(id, &x, lo, hi, fmt)) { v = (int16_t)x; W.dirty = true; }
                            track();
                        };
                        ImGui::BeginDisabled(!A.editOn);
                        ImGui::SeparatorText(kCourseNames[A.course]);
                        char f1[64], f2[64];
                        snprintf(f1, 64, "1 player: %%d  (original %d)", O0.level1p[A.course]);
                        snprintf(f2, 64, "2 players: %%d  (original %d)", O0.level2p[A.course]);
                        slider("##w1", f1, W.level1p[A.course], 0, WAVE_MAX);
                        slider("##w2", f2, W.level2p[A.course], 0, WAVE_MAX);
                        ImGui::TextDisabled("0 = flat calm, 10 = Drake Lake, 40 = Marine Fortress.");
                        if (ImGui::Button("Use for all courses")) {
                            Undo u; u.waves = true; u.wBefore2 = W;
                            for (int c = 0; c < NUM_COURSES; c++) { W.level1p[c] = W.level1p[A.course]; W.level2p[c] = W.level2p[A.course]; }
                            W.dirty = true; u.wAfter2 = W; pushUndo(u);
                        }
                        ImGui::SeparatorText("Tide (water drops on laps 2 and 3)");
                        {
                            const char* cur = W.tideCourse >= 0 ? kCourseNames[W.tideCourse] : "No course";
                            ImGui::SetNextItemWidth(-1);
                            if (ImGui::BeginCombo("##tide", cur)) {
                                Undo u; u.waves = true; u.wBefore2 = W; int before = W.tideCourse;
                                if (ImGui::Selectable("No course", W.tideCourse < 0)) W.tideCourse = -1;
                                for (int c = 0; c < NUM_COURSES; c++) if (ImGui::Selectable(kCourseNames[c], W.tideCourse == c)) W.tideCourse = (int16_t)c;
                                if (before != W.tideCourse) { W.dirty = true; u.wAfter2 = W; pushUndo(u); }
                                ImGui::EndCombo();
                            }
                            ImGui::TextDisabled("Only one course can have the tide. The original is Southern Island.");
                            slider("##t2", "Lap 2 water level: %d", W.tideLap2, -300, 0);
                            slider("##t3", "Lap 3 water level: %d", W.tideLap3, -300, 0);
                        }
                        ImGui::SeparatorText("Rolling swells");
                        slider("##sw", "Swell strength: %d  (original 50)", W.swell, 0, 300);
                        ImGui::TextDisabled("An invisible swell maker roams the course (1-player races, every course except Twilight City).");
                        ImGui::SeparatorText("Time Trial wave options");
                        slider("##tc", "Calm: %d", W.ttCalm, 0, WAVE_MAX);
                        slider("##tr", "Rough: %d", W.ttRough, 0, WAVE_MAX);
                        slider("##rmin", "Random from: %d", W.ttRandMin, 0, WAVE_MAX);
                        if (W.ttRandMax < W.ttRandMin) W.ttRandMax = W.ttRandMin;
                        slider("##rmax", "Random up to: %d", W.ttRandMax, 0, WAVE_MAX);
                        if (W.ttRandMax < W.ttRandMin) W.ttRandMin = W.ttRandMax;
                        ImGui::Separator();
                        if (ImGui::Button("Reset all waves to original")) { Undo u; u.waves = true; u.wBefore2 = W; W = O0; W.dirty = true; u.wAfter2 = W; pushUndo(u); }
                        ImGui::EndDisabled();
                        ImGui::SeparatorText("Preview");
                        ImGui::Checkbox("Animate waves", &A.previewWaves);
                        if (W.tideCourse == A.course) {
                            ImGui::TextUnformatted("Show lap:"); ImGui::SameLine();
                            ImGui::RadioButton("1", &A.previewLap, 1); ImGui::SameLine(); ImGui::RadioButton("2", &A.previewLap, 2); ImGui::SameLine(); ImGui::RadioButton("3", &A.previewLap, 3);
                        }
                        ImGui::TextDisabled("The preview is a guide; the game simulates its own water.");
                    }
                }
                ImGui::Separator();
                if (ImGui::CollapsingHeader("View options")) {
                    ImGui::Checkbox("Water plane", &A.showWater);
                    ImGui::Checkbox("Show collision in every tab", &A.showCollAlways);
                    ImGui::Checkbox("Top-down view", &A.topView);
                    ImGui::SliderFloat("Zoom", &A.dist, 500, 60000, "%.0f");
                    if (ImGui::Button("Fit course")) frameCourse();
                    ImGui::Separator();
                    ImGui::TextWrapped("ROM: %s", A.romName.c_str());
                }
            }
        }
        ImGui::End();
    }
    // ---- top-down markers: numbered circles with a heading tick (like the Mission: Impossible editor)
    if (A.loaded && A.topView && curList()) {
        updateMatrices();
        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        float fx = io.DisplaySize.x / std::max(1, A.vw), fy = io.DisplaySize.y / std::max(1, A.vh);
        float r = 12 * s;
        const ObjList& L = *curList();
        for (size_t i = 0; i < L.objs.size(); i++) {
            const Obj& o = L.objs[i]; float px, py, hx, hy;
            if (!project({(float)o.x, 0, (float)o.z}, px, py)) continue;
            px *= fx; py *= fy;
            float a = o.angle * 3.14159265f / 180;
            if (project({o.x + sinf(a) * 1000.0f, 0, o.z + cosf(a) * 1000.0f}, hx, hy)) {
                hx *= fx; hy *= fy; float dx = hx - px, dy = hy - py, l = sqrtf(dx * dx + dy * dy);
                if (l > 0) dl->AddLine(ImVec2(px + dx / l * r, py + dy / l * r), ImVec2(px + dx / l * r * 2.1f, py + dy / l * r * 2.1f), IM_COL32(240, 240, 250, 230), 3 * s);
            }
            uint32_t c = objTypeInfo(o.type).rgba;
            bool sel = (int)i == A.objSel;
            if (sel) dl->AddCircleFilled(ImVec2(px, py), r + 4 * s, IM_COL32(255, 255, 255, 255));
            dl->AddCircleFilled(ImVec2(px, py), r, IM_COL32(c >> 24, (c >> 16) & 255, (c >> 8) & 255, 255));
            dl->AddCircle(ImVec2(px, py), r, IM_COL32(10, 12, 30, 255), 0, 2 * s);
            char num[8]; snprintf(num, 8, "%zu", i);
            ImVec2 ts = ImGui::CalcTextSize(num);
            float lum = 0.3f * (c >> 24) + 0.59f * ((c >> 16) & 255) + 0.11f * ((c >> 8) & 255);
            dl->AddText(ImVec2(px - ts.x / 2, py - ts.y / 2), lum > 140 ? IM_COL32(15, 15, 25, 255) : IM_COL32(255, 255, 255, 255), num);
        }
    }
    // ---- legend along the bottom of the map
    if (A.loaded) {
        float lw = io.DisplaySize.x - pw - 20 * s;
        ImGui::SetNextWindowPos(ImVec2(10 * s, io.DisplaySize.y - 10 * s), 0, ImVec2(0, 1));
        ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(lw, 400 * s));
        ImGui::SetNextWindowBgAlpha(0.85f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.06f, 0.09f, 0.22f, 1));
        ImGui::Begin("legend", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoInputs);
        ImGui::PopStyleColor();
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 6 * A.scale));
        float lineX = 0, maxX = lw - ImGui::GetStyle().WindowPadding.x * 2; bool firstDot = true;
        auto dot = [&](uint32_t rgba, const char* txt) {
            float r0 = ImGui::GetTextLineHeight() * 0.38f;
            float itemW = r0 * 2.4f + ImGui::GetStyle().ItemSpacing.x + ImGui::CalcTextSize(txt).x;
            if (!firstDot) {  // wrap onto the next line instead of running off the edge
                if (lineX + 22 * A.scale + itemW > maxX) { lineX = 0; }  // no SameLine: next item starts a new line
                else { ImGui::SameLine(0, 22 * A.scale); lineX += 22 * A.scale; }
            }
            firstDot = false; lineX += itemW;
            ImVec2 p = ImGui::GetCursorScreenPos(); float r = r0;
            ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + r, p.y + ImGui::GetTextLineHeight() * 0.5f), r, IM_COL32(rgba >> 24, (rgba >> 16) & 255, (rgba >> 8) & 255, 255));
            ImGui::Dummy(ImVec2(r * 2.4f, ImGui::GetTextLineHeight())); ImGui::SameLine(); ImGui::TextUnformatted(txt);
        };
        if (A.mode == Mode::Waves) { char b[64]; snprintf(b, 64, "Wave strength %d", A.proj.waves.level1p[A.course]); dot(0x40B0F0FF, b); if (A.proj.waves.tideCourse == A.course) dot(0xF0D020FF, "Tide course"); }
        else if (A.mode == Mode::Collision) { dot(0xE83030FF, "Ground (ride-on)"); dot(0xFF9620FF, "Wall"); dot(0x40FFFFFF, "Open-water side"); }
        else if (A.mode == Mode::Terrain) { dot(0xFF40FFFF, "Selected vertex"); dot(0xFFFF00FF, "Brush"); }
        else {
            int cnt[6] = {0, 0, 0, 0, 0, 0};
            if (ObjList* L = curList()) for (auto& o : L->objs) { int t = o.type; int c = (t >= 0 && t < NUM_OBJ_TYPES) ? (t < 6 ? kCatOf6[t] : t < 24 ? kCatTriple[(t - 6) % 3] : 5) : 5; cnt[c]++; }
            const char* nm[6] = {"Red buoy", "Yellow buoy", "Checkpoint", "Start line", "Route marker", "Stunt object"};
            uint32_t col[6] = {0xE83030FF, 0xF0D020FF, 0x30D0E0FF, 0xFFFFFFFF, 0x9090A0FF, 0x40E060FF};
            for (int i = 0; i < 6; i++) if (cnt[i]) { char b[48]; snprintf(b, 48, "%s %d", nm[i], cnt[i]); dot(col[i], b); }
        }
        ImGui::PopStyleVar();
        ImGui::End();
    }
    // ---- status bar
    if (A.statusTime > 0) {
        ImGui::SetNextWindowPos(ImVec2(10 * s, barH + 10 * s), 0, ImVec2(0, 0));
        ImGui::SetNextWindowBgAlpha(0.8f);
        ImGui::Begin("status", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings);
        ImGui::PushTextWrapPos(io.DisplaySize.x * 0.5f); ImGui::TextUnformatted(A.status.c_str()); ImGui::PopTextWrapPos();
        ImGui::End();
        A.statusTime -= io.DeltaTime;
    }
    if (A.confirmQuit) { ImGui::OpenPopup("Unsaved changes"); A.confirmQuit = false; }
    if (ImGui::BeginPopupModal("Unsaved changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("You have changes that are not saved to a ROM yet.");
        if (ImGui::Button("Save ROM")) { doSave(); ImGui::CloseCurrentPopup(); }
        ImGui::SameLine(); if (ImGui::Button("Quit without saving")) { A.quitNow = true; ImGui::CloseCurrentPopup(); }
        ImGui::SameLine(); if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (A.showHelp) {
        ImGui::SetNextWindowSize(ImVec2(std::min(io.DisplaySize.x * 0.9f, 560 * s), 0), ImGuiCond_Always);
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x / 2, io.DisplaySize.y / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::Begin("Help", &A.showHelp, ImGuiWindowFlags_NoCollapse);
        ImGui::TextWrapped("One finger moves the map (in Edit, dragging an object moves the object instead). A tap shows details. Two fingers: pinch to zoom, twist to turn. Turn view tool: one finger turns and tilts the 3D view.");
        ImGui::TextWrapped("Mouse: left-drag = move the map (or the dragged object in Edit), right-drag = turn and tilt, wheel = zoom. Keys: E toggles Edit, W toggles water, Ctrl+Z undo, Ctrl+Y redo, Delete removes the selected object, T toggles the 3D view.");
        ImGui::TextWrapped("Collision: red ground triangles are surfaces riders ride on (beaches, slopes); orange walls stop riders. Edit them on the Collision tab.");
        ImGui::TextWrapped("Course objects: each course has several layouts (Championship Normal/Hard/Expert, Stunt Mode and others). Pick one in the Layout list. The order of objects is the route order.");
        ImGui::TextWrapped("Save ROM writes a new .z64 with your changes and a fixed checksum. Keep your original ROM as a backup.");
        ImGui::TextWrapped("Wave Race 64 Map Editor %s - (c) 2026 Muyrec - MIT License. Not affiliated with Nintendo.", platform::version().c_str());
        ImGui::End();
    }
}

static void createGLObjects() {
    A.prog = makeProg(); glGenBuffers(1, &A.dynVbo);
    glGenTextures(1, &A.whiteTex); glBindTexture(GL_TEXTURE_2D, A.whiteTex); uint32_t white = 0xFFFFFFFF;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &white);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}
// Android may drop the GL context while the file picker is open: rebuild everything that lives on the GPU.
static void recreateGL() {
    ImGui_ImplOpenGL3_DestroyDeviceObjects();
    ImGui_ImplOpenGL3_CreateDeviceObjects();
    createGLObjects();
    A.gpu = GeoGpu();
}

// ------------------------------------------------------------ main
int main(int argc, char** argv) {
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "1");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) { SDL_Log("SDL_Init: %s", SDL_GetError()); return 1; }
#ifdef WR_GLES
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    const char* glsl = "#version 100";
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    const char* glsl = "#version 120";
#endif
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24); SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
#ifdef __ANDROID__
    flags |= SDL_WINDOW_FULLSCREEN;
#endif
    int initW = getenv("WR64_W") ? atoi(getenv("WR64_W")) : 1280, initH = getenv("WR64_H") ? atoi(getenv("WR64_H")) : 800;
    A.win = SDL_CreateWindow("Wave Race 64 Map Editor", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, initW, initH, flags);
    if (!A.win) { SDL_Log("window: %s", SDL_GetError()); return 1; }
    SDL_GLContext ctx = SDL_GL_CreateContext(A.win);
    if (!ctx) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Wave Race 64 Map Editor", "OpenGL 2.1 is required but could not be started. Please update your graphics driver.", A.win); return 1; }
    SDL_GL_MakeCurrent(A.win, ctx); SDL_GL_SetSwapInterval(1);
    if (!wrLoadGL()) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Wave Race 64 Map Editor", "Your graphics driver is missing OpenGL 2.1 functions.", A.win); return 1; }

    IMGUI_CHECKVERSION(); ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); io.IniFilename = nullptr;
    A.scale = platform::uiScale();
    ImFontConfig fc; fc.OversampleH = 2;
    io.Fonts->AddFontFromMemoryCompressedTTF(RobotoMedium_compressed_data, RobotoMedium_compressed_size, 16.0f * A.scale, &fc);
    gBigFont = io.Fonts->AddFontFromMemoryCompressedTTF(RobotoMedium_compressed_data, RobotoMedium_compressed_size, 24.0f * A.scale, &fc);
    ImGui::StyleColorsDark();
    ImGuiStyle& st = ImGui::GetStyle();
    st.FramePadding = ImVec2(12, 7); st.ItemSpacing = ImVec2(9, 8); st.WindowPadding = ImVec2(12, 10);
    st.ScaleAllSizes(A.scale); st.FrameRounding = 10 * A.scale; st.WindowRounding = 0; st.ChildRounding = 10 * A.scale; st.PopupRounding = 8 * A.scale; st.GrabRounding = 8 * A.scale;
    {
        ImVec4* c = st.Colors;
        c[ImGuiCol_WindowBg] = ImVec4(0.045f, 0.06f, 0.14f, 1); c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0); c[ImGuiCol_PopupBg] = ImVec4(0.07f, 0.09f, 0.20f, 0.98f);
        c[ImGuiCol_Button] = ImVec4(0.10f, 0.14f, 0.31f, 1); c[ImGuiCol_ButtonHovered] = ImVec4(0.16f, 0.21f, 0.42f, 1); c[ImGuiCol_ButtonActive] = ImVec4(0.20f, 0.26f, 0.50f, 1);
        c[ImGuiCol_FrameBg] = ImVec4(0.08f, 0.11f, 0.25f, 1); c[ImGuiCol_FrameBgHovered] = ImVec4(0.13f, 0.17f, 0.36f, 1); c[ImGuiCol_FrameBgActive] = ImVec4(0.17f, 0.22f, 0.44f, 1);
        c[ImGuiCol_Header] = ImVec4(0.13f, 0.17f, 0.36f, 1); c[ImGuiCol_HeaderHovered] = ImVec4(0.18f, 0.23f, 0.46f, 1); c[ImGuiCol_HeaderActive] = ImVec4(1.0f, 0.54f, 0.12f, 0.6f);
        c[ImGuiCol_CheckMark] = ImVec4(1.0f, 0.54f, 0.12f, 1); c[ImGuiCol_SliderGrab] = ImVec4(1.0f, 0.54f, 0.12f, 1); c[ImGuiCol_SliderGrabActive] = ImVec4(1.0f, 0.65f, 0.3f, 1);
        c[ImGuiCol_Border] = ImVec4(0.20f, 0.25f, 0.45f, 0.6f); c[ImGuiCol_Separator] = ImVec4(0.20f, 0.25f, 0.45f, 0.6f);
        c[ImGuiCol_Text] = ImVec4(0.93f, 0.94f, 0.98f, 1); c[ImGuiCol_TextDisabled] = ImVec4(0.58f, 0.62f, 0.75f, 1);
        c[ImGuiCol_ScrollbarBg] = ImVec4(0.04f, 0.05f, 0.12f, 1); c[ImGuiCol_ScrollbarGrab] = ImVec4(0.18f, 0.23f, 0.46f, 1);
    }
    if (platform::isTouchDevice()) { st.FramePadding = ImVec2(10 * A.scale, 8 * A.scale); st.ItemSpacing = ImVec2(8 * A.scale, 8 * A.scale); st.ScrollbarSize = 22 * A.scale; st.GrabMinSize = 22 * A.scale; st.TouchExtraPadding = ImVec2(4 * A.scale, 4 * A.scale); }
    ImGui_ImplSDL2_InitForOpenGL(A.win, ctx); ImGui_ImplOpenGL3_Init(glsl);

    createGLObjects();

#if !defined(__ANDROID__) && !defined(_WIN32)
    if (getenv("WR64_ROM")) platform::openRom([](std::vector<uint8_t> d, std::string n) { loadRomBytes(std::move(d), n); });
#endif
#ifdef _WIN32
    if (argc > 1) { FILE* f = fopen(argv[1], "rb"); if (f) { std::vector<uint8_t> d; fseek(f, 0, SEEK_END); d.resize(ftell(f)); fseek(f, 0, SEEK_SET); fread(d.data(), 1, d.size(), f); fclose(f); loadRomBytes(std::move(d), argv[1]); } }
#endif
    const char* autoShot = getenv("WR64_SHOT"); int frame = 0;
    if (getenv("WR64_COURSE") && A.loaded) selectCourse(atoi(getenv("WR64_COURSE")));
    if (getenv("WR64_TOP")) A.topView = true;
    if (getenv("WR64_SEL")) A.objSel = atoi(getenv("WR64_SEL"));
    int forceTab = getenv("WR64_TAB") ? atoi(getenv("WR64_TAB")) : -1;
    if (forceTab == 1) { A.mode = Mode::Terrain; A.tool = Tool::Select; } else if (forceTab == 2) { A.mode = Mode::Collision; A.tool = Tool::Corner; } else if (forceTab == 3) { A.mode = Mode::Waves; A.tool = Tool::Camera; }
    if (getenv("WR64_EDIT")) A.editOn = true;
    if (getenv("WR64_3D")) A.topView = false;
    if (getenv("WR64_NOWATER")) A.showWater = false;
    bool running = true; bool rightDown = false, middleDown = false, uiOwns = false; std::vector<SDL_Event> pendingPtr; bool wantShot = false;
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            ImGui_ImplSDL2_ProcessEvent(&e);
            bool uiMouse = io.WantCaptureMouse;
            (void)uiMouse;
            switch (e.type) {
                case SDL_QUIT: if (A.loaded && (A.proj.anyDirty() || A.notOnDisk)) A.confirmQuit = true; else running = false; break;
                case SDL_DROPFILE: {
                    FILE* f = fopen(e.drop.file, "rb");
                    if (f) { std::vector<uint8_t> d; fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); if (n > 0 && n < 0x4000000) { d.resize(n); if (fread(d.data(), 1, n, f) == (size_t)n) loadRomBytes(std::move(d), e.drop.file); } fclose(f); }
                    SDL_free(e.drop.file); break; }
                case SDL_FINGERDOWN: A.fingers++; if (A.fingers >= 2) { A.gesture = true; if (A.strokeActive) pointerUp(); A.dragging = false; } break;
                case SDL_FINGERUP: A.fingers = std::max(0, A.fingers - 1); if (A.fingers == 0) A.gesture = false; break;
                case SDL_MULTIGESTURE:
                    if (!uiMouse && e.mgesture.numFingers >= 2) {
                        static float lx = -1, ly = -1; static Uint32 lt = 0;
                        float x = e.mgesture.x * A.vw, y = e.mgesture.y * A.vh;
                        if (SDL_GetTicks() - lt < 200 && lx >= 0) pan(x - lx, y - ly);
                        lx = x; ly = y; lt = SDL_GetTicks();
                        A.dist = std::max(300.0f, std::min(80000.0f, A.dist * (1 - e.mgesture.dDist * 4)));
                        A.yaw += e.mgesture.dTheta;
                    }
                    break;
                case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: case SDL_MOUSEMOTION:
                    pendingPtr.push_back(e); break;
                case SDL_MOUSEWHEEL: if (!uiMouse) A.dist = std::max(300.0f, std::min(80000.0f, A.dist * (e.wheel.y > 0 ? 0.88f : 1.13f))); break;
                case SDL_KEYDOWN:
                    if (io.WantTextInput) break;
                    if ((e.key.keysym.mod & KMOD_CTRL) && e.key.keysym.sym == SDLK_z) doUndo(false);
                    if ((e.key.keysym.mod & KMOD_CTRL) && e.key.keysym.sym == SDLK_y) doUndo(true);
                    if ((e.key.keysym.mod & KMOD_CTRL) && e.key.keysym.sym == SDLK_s && A.loaded) doSave();
                    if (e.key.keysym.sym == SDLK_t) A.topView = !A.topView;
                    if (e.key.keysym.sym == SDLK_e) A.editOn = !A.editOn;
                    if (e.key.keysym.sym == SDLK_w) A.showWater = !A.showWater;
                    if (e.key.keysym.sym == SDLK_F12 && getenv("WR64_SHOTDIR")) wantShot = true;
                    if (e.key.keysym.sym == SDLK_DELETE && A.editOn && A.mode == Mode::Objects && curList() && A.objSel >= 0 && curList()->objs.size() > 1) { Undo u = beginObjEdit(); curList()->objs.erase(curList()->objs.begin() + A.objSel); A.objSel = std::min(A.objSel, (int)curList()->objs.size() - 1); endObjEdit(u); }
                    break;
                case SDL_APP_DIDENTERFOREGROUND:
#ifdef __ANDROID__
                    recreateGL();
#endif
                    break;
            }
        }
        platform::pump();
        if (A.dragging && A.strokeActive && A.mode == Mode::Terrain && isBrush(A.tool) && !A.gesture) applyBrush(io.DeltaTime > 0 ? std::min(io.DeltaTime, 0.1f) : 0.016f);

        A.waveTime += io.DeltaTime > 0 ? std::min(io.DeltaTime, 0.1f) : 0.016f;
        int dw, dh; SDL_GL_GetDrawableSize(A.win, &dw, &dh); A.vw = dw; A.vh = dh;
        ImGui_ImplOpenGL3_NewFrame(); ImGui_ImplSDL2_NewFrame(); ImGui::NewFrame();
        // viewport pointer events: decided after NewFrame so ImGui knows which window is under the finger
        for (SDL_Event& pe : pendingPtr) {
            float sx = A.vw / std::max(1.0f, io.DisplaySize.x), sy = A.vh / std::max(1.0f, io.DisplaySize.y);
            bool overUi = ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) || ImGui::IsAnyItemActive() || ImGui::IsAnyItemHovered();
            if (pe.type == SDL_MOUSEBUTTONDOWN) {
                float x = pe.button.x * sx, y = pe.button.y * sy;
                if (getenv("WR64_DEBUG")) SDL_Log("down %d,%d imgui %.0f,%.0f overUi %d disp %.0fx%.0f vw %d", pe.button.x, pe.button.y, io.MousePos.x, io.MousePos.y, overUi, io.DisplaySize.x, io.DisplaySize.y, A.vw);
                if (overUi || A.gesture || A.fingers >= 2) { uiOwns = true; continue; }
                uiOwns = false;
                if (pe.button.button == SDL_BUTTON_LEFT) pointerDown(x, y);
                if (pe.button.button == SDL_BUTTON_RIGHT) { rightDown = true; A.dragging = true; A.lastX = x; A.lastY = y; }
                if (pe.button.button == SDL_BUTTON_MIDDLE) { middleDown = true; A.dragging = true; A.lastX = x; A.lastY = y; }
            } else if (pe.type == SDL_MOUSEBUTTONUP) {
                if (pe.button.button == SDL_BUTTON_RIGHT) rightDown = false;
                if (pe.button.button == SDL_BUTTON_MIDDLE) middleDown = false;
                if (!uiOwns) pointerUp();
                uiOwns = false;
            } else if (pe.type == SDL_MOUSEMOTION) {
                if (A.gesture || uiOwns) continue;
                if (overUi && !A.dragging) continue;
                pointerMove(pe.motion.x * sx, pe.motion.y * sy, rightDown, middleDown);
            }
        }
        pendingPtr.clear();
        if (A.quitNow) running = false;
        gForceTab = frame < 3 ? forceTab : -1;
        drawUI();
        ImGui::Render();
        renderScene();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (wantShot) {
            wantShot = false; static int n = 0; char path[512]; snprintf(path, sizeof path, "%s/shot_%02d.ppm", getenv("WR64_SHOTDIR"), n++);
            std::vector<uint8_t> px((size_t)dw * dh * 3); glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, dw, dh, GL_RGB, GL_UNSIGNED_BYTE, px.data());
            FILE* f = fopen(path, "wb"); if (f) { fprintf(f, "P6 %d %d 255\n", dw, dh); for (int y = dh - 1; y >= 0; y--) fwrite(&px[(size_t)y * dw * 3], 1, (size_t)dw * 3, f); fclose(f); }
        }
        SDL_GL_SwapWindow(A.win);
        frame++;
        if (autoShot && frame == 40) {
            std::vector<uint8_t> px((size_t)dw * dh * 3); glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, dw, dh, GL_RGB, GL_UNSIGNED_BYTE, px.data());
            FILE* f = fopen(autoShot, "wb"); fprintf(f, "P6 %d %d 255\n", dw, dh);
            for (int y = dh - 1; y >= 0; y--) fwrite(&px[(size_t)y * dw * 3], 1, (size_t)dw * 3, f);
            fclose(f); running = false;
        }
    }
    ImGui_ImplOpenGL3_Shutdown(); ImGui_ImplSDL2_Shutdown(); ImGui::DestroyContext();
    SDL_GL_DeleteContext(ctx); SDL_DestroyWindow(A.win); SDL_Quit();
    return 0;
}
