#include "Core/ReflectionVariance.h"
#include <iostream>
#include <stdexcept>
void Check(bool valid,const char* text){if(!valid)throw std::runtime_error(text);}
int main(){try{
    Check(ReflectionResidualVariance(10,100,1,.25f,.0001f)==.25f,"First frame must bootstrap, not report zero variance");
    Check(std::abs(ReflectionResidualVariance(2,5,4,100,.0001f)-.25f)<1e-6f,"Mature history must ignore spatial detail variance");
    Check(ReflectionResidualVariance(2,3.99f,8,0,.0001f)==.0001f,"Roundoff/negative variance must stay finite and positive");
    Check(ReflectionResidualVariance(2,5,32,0,.0001f)==ReflectionResidualVariance(2,5,8,0,.0001f),"Effective color age must cap at eight");
    for(float variance:{0.f,.0001f,.01f,1.f}){
        float same=ReflectionLuminanceWeight(0,variance,variance,4,.0001f);
        float edge=ReflectionLuminanceWeight(1,variance,variance,4,.0001f);
        Check(same==1 && std::isfinite(edge) && edge>=0 && edge<=same,"Invalid weight or constant signal darkening");
        Check(edge<=ReflectionLuminanceWeight(1,variance+1,variance+1,4,.0001f),"More uncertainty must allow more smoothing");
        Check(edge<=ReflectionLuminanceWeight(1,variance,variance,8,.0001f),"Strength must widen luminance support");
    }
    Check(ReflectionNoiseAwareWeight(100,.01f,.01f,4,.0001f,0)==1,"Untrusted history must preserve the fixed-filter support");
    Check(ReflectionNoiseAwareWeight(.2f,.01f,.01f,4,.0001f,1)==1,"Differences inside the noise interval must not become edges");
    for(float difference:{0.f,.1f,1.f,10.f}){
        float legacy=ReflectionLuminanceWeight(difference,.01f,.01f,4,.0001f);
        float aware=ReflectionNoiseAwareWeight(difference,.01f,.01f,4,.0001f,1);
        Check(std::isfinite(aware) && aware>=legacy && aware<=1,"Noise compensation must not reject more support than legacy");
        Check(ReflectionNoiseAwareWeight(difference,.01f,.01f,4,.0001f,.25f)>=aware,"Young history must not sharpen more aggressively");
    }
    std::cout<<"Variance bootstrap, mature history, floors, age cap and edge support OK\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
