#pragma once
#include "free_aim_math.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

// Opt-in eases for the two cuts the 150 ms exit position handoff leaves:
//   Position: the eye on the first native6 frames after the head camera.
//   Rotation: the view direction on the first normal4 frames after native6.
// Pure arithmetic on caller-validated values. No engine reads, no pointers.
// Both rebase against the last presented value, so a moving target is followed
// and a repeated timestamp presents the same value again.
namespace CameraHandoff {
struct Ease {
    bool active=false;
private:
    double started=0,last=0,used=0;float duration=0;
public:
    void reset(){*this=Ease{};}
    bool begin(double tick,float duration_ms) {
        reset();
        if(!std::isfinite(tick)||tick<0||!std::isfinite(duration_ms)||duration_ms<=0||duration_ms>500)return false;
        active=true;started=last=tick;duration=duration_ms;return true;
    }
    // Fraction of the remaining distance to spend on this frame. 1 = arrived
    // (or the ease ended on a clock discontinuity): present the target itself.
    double step(double tick,uint32_t max_gap_ms) {
        if(!active)return 1;
        if(!std::isfinite(tick)||tick<last||tick-last>max_gap_ms){reset();return 1;}
        last=tick;
        const double fraction=std::min(1.0,(tick-started)/duration);
        if(fraction>=1){reset();return 1;}
        const double current=fraction*fraction*(3-2*fraction);
        const double part=std::max(0.0,std::min(1.0,(current-used)/std::max(1e-12,1-used)));
        used=current;return part;
    }
};
inline bool finite3(const float p[3]){return p&&std::isfinite(p[0])&&std::isfinite(p[1])&&std::isfinite(p[2]);}
struct Position {
    Ease ease{};float last[3]{};
    void reset(){ease.reset();}
    bool active()const{return ease.active;}
    bool begin(const float from[3],double tick,float duration_ms) {
        if(!finite3(from)){reset();return false;}
        if(!ease.begin(tick,duration_ms))return false;
        for(unsigned i=0;i<3;++i)last[i]=from[i];return true;
    }
    // True: out holds an eased position. False: the ease is over or was
    // dropped (target more than max_residual away); out holds the target.
    bool apply(const float desired[3],double tick,uint32_t max_gap_ms,float out[3],float max_residual=1.0f) {
        if(!finite3(desired)){reset();return false;}
        for(unsigned i=0;i<3;++i)out[i]=desired[i];
        if(!ease.active)return false;
        double distance=0;for(unsigned i=0;i<3;++i){const double d=static_cast<double>(last[i])-desired[i];distance+=d*d;}
        if(distance>static_cast<double>(max_residual)*max_residual){reset();return false;}
        const double part=ease.step(tick,max_gap_ms);
        if(part>=1)return false;
        for(unsigned i=0;i<3;++i)out[i]=static_cast<float>(last[i]+(desired[i]-last[i])*part);
        for(unsigned i=0;i<3;++i)last[i]=out[i];return true;
    }
};
inline float dot(FreeAim::Q a,FreeAim::Q b){return a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w;}
inline float degrees_between(FreeAim::Q a,FreeAim::Q b) {
    return 2*std::acos(std::min(1.0f,std::fabs(dot(a,b))))*180/FreeAim::PI;
}
inline FreeAim::Q normalised(FreeAim::Q q) {
    const float n=std::sqrt(dot(q,q));if(!(n>0))return {};
    return {q.x/n,q.y/n,q.z/n,q.w/n};
}
// Shortest-arc interpolation; t=0 gives a, t=1 gives b (with b's sign).
inline FreeAim::Q slerp(FreeAim::Q a,FreeAim::Q b,float t) {
    float d=dot(a,b);if(d<0){a={-a.x,-a.y,-a.z,-a.w};d=-d;}
    if(d>.9995f)return normalised({a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t,a.w+(b.w-a.w)*t});
    const float angle=std::acos(std::min(1.0f,d)),s=std::sin(angle);
    const float wa=std::sin((1-t)*angle)/s,wb=std::sin(t*angle)/s;
    return normalised({a.x*wa+b.x*wb,a.y*wa+b.y*wb,a.z*wa+b.z*wb,a.w*wa+b.w*wb});
}
struct Rotation {
    Ease ease{};FreeAim::Q last{};
    void reset(){ease.reset();}
    bool active()const{return ease.active;}
    bool begin(FreeAim::Q from,double tick,float duration_ms) {
        if(!FreeAim::valid(from)){reset();return false;}
        if(!ease.begin(tick,duration_ms))return false;
        last=normalised(from);return true;
    }
    // Same contract as Position::apply. A turn larger than max_degrees is a
    // different view, not a handoff: it is presented at once.
    bool apply(FreeAim::Q desired,double tick,uint32_t max_gap_ms,FreeAim::Q& out,float max_degrees=120.0f) {
        out=desired;
        if(!FreeAim::valid(desired)){reset();return false;}
        if(!ease.active)return false;
        if(degrees_between(last,desired)>max_degrees){reset();return false;}
        const double part=ease.step(tick,max_gap_ms);
        if(part>=1)return false;
        out=slerp(last,desired,static_cast<float>(part));
        if(!FreeAim::valid(out)){out=desired;reset();return false;}
        last=out;return true;
    }
};
// The setter's rotation argument must be proven to be the camera's world
// rotation in matrix_q's convention before it is ever rewritten: each normal4
// frame compares the rotation forwarded on the previous frame with the world
// matrix that frame produced. Near-identity rotations prove nothing (a
// conjugate convention agrees there), so only clearly rotated samples count.
struct Proof {
    uint32_t matches=0;uint64_t mismatches=0;bool proven=false;
    static constexpr uint32_t REQUIRED=12;
    void reset(){*this=Proof{};}
    void sample(FreeAim::Q forwarded,FreeAim::Q rendered) {
        if(!FreeAim::valid(forwarded)||!FreeAim::valid(rendered))return;
        if(std::fabs(forwarded.w)>.98f)return;
        if(degrees_between(forwarded,rendered)<=.25f){if(++matches>=REQUIRED)proven=true;}
        else {++mismatches;matches=0;proven=false;}
    }
};
}
