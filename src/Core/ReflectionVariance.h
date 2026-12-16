#pragma once
#include <algorithm>
#include <cmath>

// Residual-noise proxy, not an unbiased variance of correlated/clipped history.
inline float ReflectionResidualVariance(float mean,float second,float age,float bootstrap,float floor){
    const float temporal=std::max(0.f,second-mean*mean)/std::clamp(age,1.f,8.f);
    const float blend=std::clamp((age-1.f)/3.f,0.f,1.f);
    return std::max(age>=4.f?temporal:bootstrap*(1.f-blend)+temporal*blend,floor);
}
inline float ReflectionLuminanceWeight(float difference,float a,float b,float strength,float floor){
    const float sigma=strength*std::sqrt(std::max(a+b,floor));
    return std::exp(-std::abs(difference)/std::max(sigma,.0001f));
}
inline float ReflectionNoiseAwareWeight(float difference,float a,float b,float strength,float floor,float confidence){
    const float deviation=std::sqrt(std::max(a+b,floor));
    const float signal=std::max(0.f,std::abs(difference)-2.f*deviation);
    const float edge=std::exp(-signal/std::max(strength*deviation,.0001f));
    return 1.f-std::clamp(confidence,0.f,1.f)*(1.f-edge);
}
