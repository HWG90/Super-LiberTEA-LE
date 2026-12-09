// Host arithmetic fixture: g++ -std=c++17 -O2 camera_handoff_fixture.cpp -o /tmp/handoff && /tmp/handoff
#include "camera_handoff.h"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);std::abort();}}while(0)
using namespace CameraHandoff;
static unsigned cases=0;
static void pass(const char* name){++cases;std::printf("PASS %s\n",name);}
static bool near(float a,float b,float e=.0001f){return std::fabs(a-b)<=e;}
int main(){
    {   // Smoothstep toward a fixed target, exact at the end, at several rates.
        for(double frame:{33.3,16.6,6.94,4.17}) {
            Position p;const float from[3]{0,0,0},to[3]{.4f,0,0};float out[3]{};CHECK(p.begin(from,1000,150));
            CHECK(p.apply(to,1000,250,out)&&near(out[0],0));
            float previous=0;double t=1000;
            while(t+frame<1150){t+=frame;CHECK(p.apply(to,t,250,out));
                const double x=(t-1000)/150,e=x*x*(3-2*x);CHECK(near(out[0],static_cast<float>(.4*e),.0005f)&&out[0]>=previous);previous=out[0];}
            CHECK(!p.apply(to,1150.001,250,out)&&out[0]==to[0]&&!p.active());
        }
        pass("position ease follows smoothstep at 30 60 144 240 Hz and ends exactly on the target");
    }
    {   // A repeated timestamp presents the same value; a moving target is followed without a jump.
        Position p;const float from[3]{0,0,0};float to[3]{.4f,0,0},out[3]{},again[3]{};CHECK(p.begin(from,0,150));
        CHECK(p.apply(to,75,250,out)&&near(out[0],.2f));CHECK(p.apply(to,75,250,again)&&again[0]==out[0]);
        to[1]=.3f;CHECK(p.apply(to,90,250,again)&&again[0]>out[0]&&again[1]>0&&again[1]<.1f);
        pass("repeated timestamps hold and a moving target is rebased");
    }
    {   // Guards: distance, gap, backwards clock, bad input, zero duration.
        const float from[3]{0,0,0},far[3]{1.2f,0,0},to[3]{.3f,0,0};float out[3]{};
        Position a;CHECK(a.begin(from,0,150));CHECK(!a.apply(far,10,250,out)&&out[0]==far[0]&&!a.active());
        Position b;CHECK(b.begin(from,0,150));CHECK(!b.apply(to,300,250,out)&&out[0]==to[0]&&!b.active());
        Position c;CHECK(c.begin(from,100,150));CHECK(c.apply(to,110,250,out));CHECK(!c.apply(to,105,250,out)&&out[0]==to[0]);
        Position d;const float bad[3]{NAN,0,0};CHECK(!d.begin(bad,0,150)&&!d.begin(from,0,0)&&!d.begin(from,0,501)&&!d.active());
        CHECK(!d.apply(to,0,250,out)&&out[0]==to[0]);
        pass("far targets clock gaps backwards time and invalid input present the target at once");
    }
    {   // Rotation: starts at the old view, halfway at the midpoint, exact at the end.
        const auto from=FreeAim::look(.8f,.2f),to=FreeAim::look(.8f,-.6f);FreeAim::Q out{};
        Rotation r;CHECK(r.begin(from,0,200));
        CHECK(r.apply(to,0,250,out)&&degrees_between(out,from)<.01f);
        CHECK(r.apply(to,100,250,out)&&near(degrees_between(out,to),degrees_between(from,to)/2,.05f)&&FreeAim::valid(out));
        CHECK(!r.apply(to,200.01,250,out)&&out.x==to.x&&out.y==to.y&&out.z==to.z&&out.w==to.w);
        // The negated quaternion is the same rotation: no long way round.
        Rotation n;CHECK(n.begin(from,0,200));const FreeAim::Q negative{-to.x,-to.y,-to.z,-to.w};
        CHECK(n.apply(negative,100,250,out)&&near(degrees_between(out,to),degrees_between(from,to)/2,.05f));
        // More than 120 degrees is a different view.
        Rotation w;CHECK(w.begin(FreeAim::look(0,0),0,200));const auto behind=FreeAim::look(2.6f,0);
        CHECK(!w.apply(behind,10,250,out)&&out.z==behind.z&&!w.active());
        Rotation bad;CHECK(!bad.begin({0,0,0,0},0,200));
        pass("rotation ease takes the short arc, ends exactly and refuses large turns");
    }
    {   // Proof: needs clearly rotated agreeing samples; a conjugate convention never proves.
        Proof p;const auto q=FreeAim::look(1.1f,.3f);
        for(unsigned i=0;i<Proof::REQUIRED-1;++i)p.sample(q,q);CHECK(!p.proven);p.sample(q,q);CHECK(p.proven);
        p.sample(q,FreeAim::inv(q));CHECK(!p.proven&&p.mismatches==1&&p.matches==0);
        Proof identity;for(unsigned i=0;i<100;++i)identity.sample(FreeAim::look(.01f,0),FreeAim::look(.01f,0));CHECK(!identity.proven);
        Proof conjugate;for(unsigned i=0;i<100;++i)conjugate.sample(q,FreeAim::inv(q));CHECK(!conjugate.proven&&conjugate.mismatches==100);
        pass("rotation proof needs twelve rotated agreeing frames and resets on any disagreement");
    }
    std::printf("Camera handoff fixture PASS: %u cases\n",cases);return 0;
}
