#include "WeatherVisualAdapter.h"
#include <cassert>
#include <limits>
#include <cstdio>
using namespace weather;
int main(){
    Snapshot s{3,16,1,71,.42f,0,1,12,30,0,0,0,1,65,0,1};
    auto f=[&](Snapshot t,U w=161,U scale=1){return WeatherVisualAdapter::Pack(t,s,w,91,2,scale,144,15,1,1);};
    assert(!(f(s).flags&128));
    for(int i=0;i<11;i++){
        Snapshot t=s;
        switch(i){
            case 0:t.epoch++;break;
            case 1:t.seed++;break;
            case 2:t.seconds-=1;break;
            case 3:t.yaw=1;break;
            case 4:t.fov=1.1f;break;
            case 5:t.sunElevation=10;break;
            case 6:t.eyeZ=400;break;
            case 7:t.seconds+=1;break;
            case 8:t.inner=.6f;break;
            case 9:t.idB=7;break;
            case 10:t.windMps+=9;break;
        }
        assert(f(t).flags&128);
    }
    for(int i=0;i<7;i++){
        Snapshot t=s;
        switch(i){
            case 0:t.windMps=std::numeric_limits<float>::quiet_NaN();break;
            case 1:t.idA=25;break;
            case 2:t.outer=1.1f;break;
            case 3:t.fov=0;break;
            case 4:t.eyeX=8000;break;
        }
        bool rejected=false;
        try{f(t,i==5?0:161,i==6?0:1);}catch(const std::invalid_argument&){rejected=true;}
        assert(rejected);
    }
    auto prev=s;prev.yaw=std::numeric_limits<float>::quiet_NaN();
    bool invalid=false;
    try{WeatherVisualAdapter::Pack(s,prev,160,90,1,1,96,0,1,1);}catch(const std::invalid_argument&){invalid=true;}
    assert(invalid);
    FrameInputs src{18,18,18,9,8,1920,1080,true,true,true,true,true,true};
    assert(src.Ready());
    for(int i=0;i<10;i++){
        auto t=src;
        switch(i){
            case 0:t.depthGeneration--;break;
            case 1:t.colorGeneration--;break;
            case 2:t.completedFence=UINT64_MAX;break;
            case 3:t.slotFence=11;break;
            case 4:t.linearHDR=false;break;
            case 5:t.opaqueDepthReady=false;break;
            case 6:t.worldDepthOnly=false;break;
            case 7:t.singleFogOwner=false;break;
            case 8:t.readOnlyDepth=false;break;
            case 9:t.classicDisabled=false;break;
        }
        assert(!t.Ready());
    }
    std::puts("PASS ABI=128 positive=2 historyReset=11 invalid=8 staleOrIncompatible=10");
}
