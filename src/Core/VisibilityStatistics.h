#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

struct VisibilityCounts {
    uint32_t total=0, submitted=0, frustumRejected=0, occluded=0;
    uint32_t Rejected() const { return frustumRejected+occluded; }
};
inline VisibilityCounts MakeVisibilityCounts(uint32_t total,uint32_t frustum,uint32_t submitted,uint32_t occluded) {
    if(frustum>total || uint64_t(submitted)+occluded!=frustum)
        throw std::runtime_error("Visibility counters do not partition the tracked instances");
    return {total,submitted,total-frustum,occluded};
}
struct VisibilityGroup {
    std::string name;
    VisibilityCounts counts;
};
struct VisibilityReport {
    bool available=false, completed=false, frustumEnabled=false, occlusionEnabled=false;
    VisibilityCounts counts;
    std::vector<VisibilityGroup> groups;
    uint32_t drawCommands=0;
    bool inspectorEnabled=false;
    int selectedGroup=0, selectedInstance=0, selectedGroupSize=0, previewMip=0, mipLevels=0;
    std::string inspectorStatus;
};
