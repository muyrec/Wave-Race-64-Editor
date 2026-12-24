#include "../core/wr64.h"
#include <cstdio>
#include <fstream>
#include <iterator>
using namespace wr64;
int main(int argc,char**argv){ std::ifstream f(argv[1],std::ios::binary); std::vector<uint8_t> r((std::istreambuf_iterator<char>(f)),{}); Project p; std::string e; p.load(r,e);
 auto& w=p.waves; printf("valid %d calm %d rough %d rand %d-%d tide c%d %d %d swell %d\n",w.valid,w.ttCalm,w.ttRough,w.ttRandMin,w.ttRandMax,w.tideCourse,w.tideLap2,w.tideLap3,w.swell);
 for(int c=0;c<9;c++) printf(" %s %d/%d\n",kCourseNames[c],w.level1p[c],w.level2p[c]);
 if(argc>2){ w.level1p[0]=70; w.tideCourse=0; w.tideLap2=-60; w.tideLap3=-120; w.swell=120; w.ttRandMin=5; w.ttRandMax=60; w.dirty=true;
   std::vector<uint8_t> out; std::string rep; p.buildRom(out,rep); Project q; q.load(out,e); auto& v=q.waves;
   printf("reloaded: DP %d tide c%d %d %d swell %d rand %d-%d | %s\n",v.level1p[0],v.tideCourse,v.tideLap2,v.tideLap3,v.swell,v.ttRandMin,v.ttRandMax,rep.c_str());
   std::ofstream o(argv[2],std::ios::binary); o.write((char*)out.data(),out.size()); } }
