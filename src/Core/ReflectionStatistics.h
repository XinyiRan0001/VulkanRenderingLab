#pragma once

// Current controls and the latest completed timing intervals are intentionally
// separate: live controls can change before a new GPU timing result arrives.
struct RoughReflectionReport {
    bool boundaryFilter=false;
    bool varianceFilter=false;
    bool varianceNoiseAware=true;
    float varianceStrength=4.f,varianceFloor=.0001f;
    unsigned int historyFrames=0;
    const char* historyStatus="Disabled";
    bool available=false, enabled=false, filtered=false, temporal=false, reprojection=false, hitReprojection=false, historyBilinear=false, timingValid=false;
    int samples=0,display=0,supportPolicy=-1,policy=0,timedSamples=0,timedPolicy=0;
    unsigned int timingTag=0;
    double traceMs=0, spatialMs=0, temporalMs=0, totalMs=0;
};
