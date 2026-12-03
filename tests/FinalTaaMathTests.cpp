#include "Core/FinalTaaMath.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
int main(){try{
    glm::vec2 sum(0);
    for(uint32_t i=0;i<8;++i){
        const auto value=TaaJitter(i);sum+=value;
        if(std::abs(value.x)>=.5f || std::abs(value.y)>=.5f || value!=TaaJitter(i+8))throw std::runtime_error("Invalid TAA jitter cycle");
    }
    if(glm::length(sum)>1e-6f || std::abs(TaaJitter(0).x-.0546875f)>1e-6f)throw std::runtime_error("TAA finite cycle must remain centered");
    std::cout<<"Centered subpixel TAA jitter bounds, phase wrapping and mean verified\n";
}catch(const std::exception& e){std::cerr<<e.what();return 1;}}
