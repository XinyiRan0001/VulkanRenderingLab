#pragma once
#include <glm/glm.hpp>
#include <cstdint>
inline float TaaRadicalInverse(uint32_t n,uint32_t base){
    float value=0,scale=1;while(n){scale/=float(base);value+=float(n%base)*scale;n/=base;}return value;
}
// Center the finite eight-phase cycle, rather than leaving a subpixel mean shift.
inline glm::vec2 TaaJitter(uint32_t phase){
    glm::vec2 center(0);for(uint32_t i=1;i<=8;++i)center+=glm::vec2(TaaRadicalInverse(i,2),TaaRadicalInverse(i,3));
    const auto sample=phase%8+1;
    return glm::vec2(TaaRadicalInverse(sample,2),TaaRadicalInverse(sample,3))-center/8.f;
}
