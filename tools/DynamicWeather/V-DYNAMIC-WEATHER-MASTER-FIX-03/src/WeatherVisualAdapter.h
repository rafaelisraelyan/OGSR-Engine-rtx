#pragma once
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <algorithm>

namespace weather {
using U=uint32_t;
// Значения времени принадлежат вызывающей стороне. Метры переводятся в километры один раз.
struct Snapshot {
    U idA, idB, idC, seed;
    float inner, outer, seconds, windMps, sunElevation, eyeX, eyeZ, yaw, fov, eyeY, pitch;
    U epoch;
};
struct alignas(16) Params {
    U width,height,frame,scale;
    U scene,steps,seed,flags;
    float time,dt,sun,wind;
    float x,z,yaw,fov;
    float px,pz,pyaw,pfov;
    float mix,exposure,pitch,ppitch;
    U a,b,c; float outer;
    float inner,y,py,lighting;
    U filter,shape,options,band;
};
static_assert(sizeof(Params)==144);
struct WeatherVisualAdapter {
    static Params Pack(const Snapshot& s,const Snapshot& prev,U w,U h,U frame,U scale,U steps,U flags,float exposure,float lighting) {
        for(auto v:{prev.seconds,prev.windMps,prev.sunElevation,prev.eyeX,prev.eyeY,prev.eyeZ,prev.yaw,prev.fov,prev.pitch,prev.inner,prev.outer,s.inner,s.outer,s.seconds,s.windMps,s.sunElevation,s.eyeX,s.eyeZ,s.yaw,s.fov,s.eyeY,s.pitch,exposure,lighting})
            if(!std::isfinite(v)) throw std::invalid_argument("nonfinite");
        if(!w||!h||w>2560||h>1440||scale<1||scale>3||steps<4||steps>6144||
           s.idA>24||s.idB>24||s.idC>24||s.inner<0||s.outer<0||s.inner>1||s.outer>1||
           std::abs(s.sunElevation)>90||s.fov<.25f||s.fov>2.6f||std::abs(s.windMps)>150||
           std::abs(s.eyeX)>6000||s.eyeZ< -4000||s.eyeZ>16000||s.eyeY<0||s.eyeY>7000||
           exposure<=0||exposure>32||lighting<0||lighting>2) throw std::invalid_argument("snapshot domain");
        const float delta=s.seconds-prev.seconds;
        const bool reset=!frame||s.epoch!=prev.epoch||s.seed!=prev.seed||delta<0||delta>.26f||
            std::abs(s.yaw-prev.yaw)>.24f||std::abs(s.pitch-prev.pitch)>.24f||
            std::abs(s.eyeX-prev.eyeX)+std::abs(s.eyeZ-prev.eyeZ)+std::abs(s.eyeY-prev.eyeY)>350||
            s.idA!=prev.idA||s.idB!=prev.idB||s.idC!=prev.idC||std::abs(s.inner-prev.inner)>.045f||std::abs(s.outer-prev.outer)>.045f||s.fov!=prev.fov||std::abs(s.sunElevation-prev.sunElevation)>2||std::abs(s.windMps-prev.windMps)>3||prev.fov<.25f||prev.fov>2.6f;
        return {w,h,frame,scale,s.idA,steps,s.seed,flags|(reset?128u:0u),s.seconds,reset?0:delta,
            s.sunElevation*.01745329252f,s.windMps*.001f,s.eyeX*.001f,s.eyeZ*.001f,s.yaw,s.fov,
            prev.eyeX*.001f,prev.eyeZ*.001f,prev.yaw,prev.fov,s.inner,exposure,s.pitch,prev.pitch,
            s.idA,s.idB,s.idC,s.outer,s.inner,s.eyeY*.001f,prev.eyeY*.001f,lighting};
    }
};
// Точки подключения NativeFrame. Источник глубины и границы не принадлежат погоде.
struct FrameInputs {
    uint64_t frameId, depthGeneration, colorGeneration, completedFence, slotFence;
    U width,height;
    bool linearHDR, opaqueDepthReady, worldDepthOnly, singleFogOwner, readOnlyDepth, classicDisabled;
    bool Ready() const {
        return frameId&&depthGeneration==frameId&&colorGeneration==frameId&&completedFence!=UINT64_MAX&&
          completedFence>=slotFence&&width&&height&&linearHDR&&opaqueDepthReady&&worldDepthOnly&&
          singleFogOwner&&readOnlyDepth&&classicDisabled;
    }
};
}
