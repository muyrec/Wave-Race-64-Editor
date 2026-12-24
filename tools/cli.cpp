#include "../core/wr64.h"
#include "../core/mio0.h"
#include <cstdio>
#include <fstream>
#include <iterator>
using namespace wr64;
int main(int argc, char** argv) {
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> rom((std::istreambuf_iterator<char>(f)), {});
    Project p; std::string err;
    if (!p.load(rom, err)) { printf("ERR %s\n", err.c_str()); return 1; }
    printf("lists %zu\n", p.lists.size());
    for (int c = 0; c < NUM_COURSES; c++) {
        p.loadGeometry(c);
        auto& g = p.courses[c].geo1p; auto& g2 = p.courses[c].geo2p;
        int tex = 0; for (auto& t : g.tris) if (t.tex >= 0) tex++;
        printf("%-16s lists %zu  1P: verts %zu tris %zu (textured %d) textures %zu seg %zu tex %zu | 2P tris %zu\n", kCourseNames[c], p.courses[c].lists.size(),
               g.verts.size(), g.tris.size(), tex, g.textures.size(), g.seg.size(), g.texSeg.size(), g2.tris.size());
    }
    for (auto& L : p.lists) if (L.course == 1) { printf("  list @%08x n=%zu blk %d used by:", L.origAddr, L.objs.size(), L.block); for (auto& u : L.usedBy) printf(" [%s]", u.c_str()); printf("\n"); }
    // round-trip mio0
    std::vector<uint8_t> a = p.courses[1].geo1p.seg, b; auto c = mio0::compress(a);
    printf("mio0 rt %d size %zu vs orig %u\n", mio0::decompress(c, 0, b) && b == a, c.size(), p.courses[1].geo1p.romEnd - p.courses[1].geo1p.romStart);
    if (argc > 2) {
        // test edit: move start line of Sunny Beach championship normal list 1 & add an object; raise a vertex
        for (auto& L : p.lists) if (L.course == 1 && L.origAddr == 0x80306808) {
            for (auto& o : L.objs) if (o.type == 3) { o.x += 400; }
            L.objs.push_back(L.objs.back()); L.dirty = true;
        }
        std::vector<uint8_t> out; std::string rep;
        bool ok = p.buildRom(out, rep); printf("build %d: %s\n", ok, rep.c_str());
        std::ofstream o(argv[2], std::ios::binary); o.write((char*)out.data(), out.size());
        Project q; printf("reload %d\n", q.load(out, err));
        for (auto& L : q.lists) if (L.course == 1 && L.usedBy[0] == p.lists[0].usedBy[0]) {}
        for (auto& L : q.lists) if (L.course == 1) printf("  q list @%08x n=%zu\n", L.origAddr, L.objs.size());
    }
}
