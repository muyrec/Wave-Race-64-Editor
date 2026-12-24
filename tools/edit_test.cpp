#include "../core/wr64.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
using namespace wr64;
int main(int argc, char** argv) {
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> rom((std::istreambuf_iterator<char>(f)), {});
    Project p; std::string err; p.load(rom, err);
    int course = atoi(argv[3]); const char* mode = argv[4];
    if (!strcmp(mode, "objs")) for (auto& L : p.lists) if (L.course == course) { for (auto& o : L.objs) if (o.type != 3) o.x += 600; L.dirty = true; }
    if (!strcmp(mode, "grow")) for (auto& L : p.lists) if (L.course == course) { auto c = L.objs; for (auto o : c) { if (o.type < 2 || (o.type>=6 && o.type<24 && (o.type-6)%3<2)) { o.z += 250; L.objs.push_back(o);} } L.dirty = true; }
    if (!strcmp(mode, "terrain")) { p.loadGeometry(course); auto& g = p.courses[course].geo1p; for (uint32_t i = 0; i < g.verts.size(); i++) if (g.verts[i].y > 20) g.setVertex(i, g.verts[i].x, g.verts[i].y * 3, g.verts[i].z); }
    std::vector<uint8_t> out; std::string rep; bool ok = p.buildRom(out, rep);
    printf("%d %s\n", ok, rep.c_str());
    std::ofstream o(argv[2], std::ios::binary); o.write((char*)out.data(), out.size());
}
