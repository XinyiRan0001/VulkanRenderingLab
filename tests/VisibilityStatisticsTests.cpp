#include "Core/VisibilityStatistics.h"
#include <iostream>
#include <limits>

void Check(bool value) { if(!value) throw std::runtime_error("Visibility partition check failed"); }
int main() {
    try {
        const auto counts=MakeVisibilityCounts(800,300,120,180);
        Check(counts.frustumRejected==500 && counts.Rejected()==680 && counts.submitted==120);
        Check(MakeVisibilityCounts(0,0,0,0).Rejected()==0);
        Check(MakeVisibilityCounts(800,800,800,0).Rejected()==0);
        Check(MakeVisibilityCounts(800,800,0,800).Rejected()==800);
        int rejected=0;
        for(const auto& c:std::vector<std::vector<uint32_t>>{{4,5,5,0},{4,4,3,2},
            {4,4,std::numeric_limits<uint32_t>::max(),5}}) {
            try { MakeVisibilityCounts(c[0],c[1],c[2],c[3]); }
            catch(const std::runtime_error&) { ++rejected; }
        }
        Check(rejected==3);
        std::cout << "Visibility partition and overflow checks passed\n";
        return 0;
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
