#include "../core/wr64.h"
#include <cstdio>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
using namespace wr64;
static float bf(const uint8_t* p){ uint32_t u=be32(p); float f; memcpy(&f,&u,4); return f; }
int main(int argc,char**argv){
  std::ifstream f(argv[1],std::ios::binary); std::vector<uint8_t> rom((std::istreambuf_iterator<char>(f)),{});
  Project p; std::string e; p.load(rom,e);
  for (auto& K : p.colls) {
    // compare recomputed records with original
    uint32_t ent = 0x800DC538 + 0x20*K.block - 0x80045800; uint32_t bs = be32(&p.rom[ent]);
    double worst=0; int bad=0;
    for (size_t i=0;i<K.tris.size();i++){ uint8_t rec[64]; collTriToRecord(K.tris[i],rec); const uint8_t* o=&p.rom[bs + K.a3[1]-0x80306800 + 64*i];
      for(int k=0;k<16;k++){ double a=bf(rec+4*k), b=bf(o+4*k); double d=fabs(a-b)/(k==15||k<3?1.0:1.0); if(d>worst) worst=d; if(d>0.05) {bad++; break;} } }
    printf("%-16s %-22s blk %2d tris %3zu walls %3zu  g3 %dx%d sh%d flag%d  g2 %dx%d sh%d flag%d  worst %.4f bad %d slots3 %zu slots2 %zu\n", kCourseNames[K.course], K.label.c_str(), K.block, K.tris.size(), K.walls.size(),
      K.g3.cellsX,K.g3.cellsZ,K.g3.shiftX,K.g3.flag, K.g2.cellsX,K.g2.cellsZ,K.g2.shiftX,K.g2.flag, worst, bad, K.slots3[1].size(), K.slots2[1].size());
  }
  if (argc>2) {
    const char* mode=argv[3]; int course=atoi(argv[4]);
    for (auto& K : p.colls) {
      if (!strcmp(mode,"rt")) K.dirty=true;
      if (!strcmp(mode,"nowalls") && K.course==course) { K.walls.clear(); K.tris.clear(); K.dirty=true; }
      if (!strcmp(mode,"ramp") && K.course==course) {
        float x0=-1500,x1=1500,zl=300,zh=-150;
        K.tris.push_back({{{x0,-20,zl},{x1,-20,zl},{x1,300,zh}}}); K.tris.push_back({{{x0,-20,zl},{x1,300,zh},{x0,300,zh}}}); K.dirty=true; }
      if (!strcmp(mode,"barrier") && K.course==course) { // wall + tall tris across the start straight
        for (int i=0;i<30;i++){ float x=-4000+i*300; K.walls.push_back({x,-200,x+300,-200}); } K.dirty=true; }
    }
    std::vector<uint8_t> out; std::string rep; bool ok=p.buildRom(out,rep); printf("build %d %s\n",ok,rep.c_str());
    std::ofstream o(argv[2],std::ios::binary); o.write((char*)out.data(),out.size());
    Project q; q.load(out,e); int diff=0;
    for (size_t k=0;k<p.colls.size();k++){ auto&A=p.colls[k]; auto&B=q.colls[k]; if(A.tris.size()!=B.tris.size()||A.walls.size()!=B.walls.size()) {diff++; continue;}
      for(size_t i=0;i<A.tris.size();i++) for(int v=0;v<3;v++) for(int c=0;c<3;c++) if(fabs(A.tris[i].v[v][c]-B.tris[i].v[v][c])>0.5) diff++;
      for(size_t i=0;i<A.walls.size();i++) if(fabs(A.walls[i].x1-B.walls[i].x1)>0.5||fabs(A.walls[i].z1-B.walls[i].z1)>0.5) diff++; }
    printf("reload diffs %d\n",diff);
  }
}
