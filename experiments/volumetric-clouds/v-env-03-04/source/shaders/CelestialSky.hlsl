#include "AtmosphereTransportSky.hlsl"

cbuffer CelestialOptions : register(b4)
{
    float4 Disk; // sin(радиус), проекционный телесный угол, переключатель диска, видимость фона
    float4 MoonDisk; // Направление и sin(углового радиуса).
    float4 MoonLighting; // Направление от Луны к Солнцу и диффузное альбедо.
};

static const float ElevationSpan = 0.75f*Pi;
StructuredBuffer<float4> FrameStars : register(t4);
StructuredBuffer<uint2> StarRanges : register(t5);

float3 CelestialDirection(uint2 pixel)
{
    const float a = ((pixel.x+.5f)/FrameWidth-.5f)*(2.0f*Pi);
    const float e = Pi*.5f-(pixel.y+.5f)/FrameHeight*ElevationSpan;
    return DirectionAt(e, a);
}

float PixelSolidAngle(uint y)
{
    const float top = Pi*.5f-float(y)/FrameHeight*ElevationSpan;
    return (2.0f*Pi/FrameWidth)*(sin(top)-sin(top-ElevationSpan/FrameHeight));
}

float2 CelestialPixel(float3 ray)
{
    const float az = atan2(ray.z, ray.x);
    const float el = atan2(ray.y, length(ray.xz));
    return float2((az/(2.0f*Pi)+.5f)*FrameWidth-.5f,
                  (Pi*.5f-el)/ElevationSpan*FrameHeight-.5f);
}

float PixelWeight(float3 ray, uint2 pixel)
{
    const float2 centre = CelestialPixel(ray);
    const float horizontal = abs(centre.x-pixel.x);
    const float vertical = max(0.0f, 1.0f-abs(centre.y-pixel.y));
    const float edge = (centre.y < 0.0f && pixel.y == 0) ||
        (centre.y > FrameHeight-1 && pixel.y == FrameHeight-1) ? 1.0f : vertical;
    return max(0.0f, 1.0f-min(horizontal, FrameWidth-horizontal))*edge;
}

[numthreads(32,1,1)]
void LookupCelestialSky(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Count)
        return;
    const uint2 pixel = uint2(id.x%FrameWidth, id.x/FrameWidth);
    const InputRay a = Inputs[0];
    const float3 ray = CelestialDirection(pixel);
    const bool ground = BoundedSegment(a, (RayPoint)0, ray, 1e30f).span.ground;
    const float2 axis = a.sun.xz;
    const float azimuth = atan2(abs(ray.z*axis.x-ray.x*axis.y), dot(ray.xz, axis));
    const float horizon = ZenithHorizon(a);
    const float relative = (ray.y-horizon)/((ground ? -1.0f : 1.0f)-horizon);
    const float2 uv = sqrt(saturate(float2(azimuth/Pi, relative)));
    const float layer = ground ? 4 : 0;
    OutputRay value;
    value.radiance = Sky.SampleLevel(LutSampler, float3(uv, layer), 0);
    value.solar = Sky.SampleLevel(LutSampler, float3(uv, layer+1), 0);
    value.transmission = Sky.SampleLevel(LutSampler, float3(uv, layer+2), 0);
    value.interval = Sky.SampleLevel(LutSampler, float3(uv, layer+3), 0);
    Outputs[Offset+id.x] = value;
}

float3 DiskTangent(float3 centre)
{
    return normalize(cross(abs(centre.y) < .99f ? float3(0,1,0) : float3(1,0,0), centre));
}

float MoonCosine(float3 centre, float3 radial, float rho, float sinRadius, float cosTheta, float3 light)
{
    const float depth = sqrt(max(0.0f, 1.0f-rho*rho));
    const float3 normal = radial*rho*(cosTheta-sinRadius*depth)-
        centre*(sinRadius*rho*rho+cosTheta*depth);
    return max(0.0f, dot(normal, light));
}

void DrawDisk(uint lane, bool lunar)
{
    if (lane >= Count)
        return;
    const uint2 pix = uint2(lane%FrameWidth, lane/FrameWidth);
    const InputRay a = Inputs[0];
    const float3 centre = lunar ? normalize(MoonDisk.xyz) : normalize(a.sun.xyz);
    const float radius = lunar ? MoonDisk.w : Disk.x;
    const float projected = lunar ? Pi*radius*radius : Disk.y;
    const float bound = asin(radius) + 2.0f*Pi/FrameWidth + ElevationSpan/FrameHeight;
    OutputRay value = (OutputRay)0;
    if (radius > 0.0f && (lunar || Disk.z > 0.0f) && dot(centre, CelestialDirection(pix)) >= cos(bound))
    {
        const float3 u = DiskTangent(centre), v = cross(centre, u);
        const uint radialCount = 16, azimuthCount = 32;
        const float samples = radialCount*azimuthCount;
        const float3 radiance = a.irradiance.xyz*(lunar ? MoonLighting.w/Pi : 1.0f/projected);
        float3 accumulated = 0.0f;
        float visibleMeasure = 0.0f, visibleFraction = 0.0f, unoccludedFraction = 0.0f;
        [loop] for (uint j = 0; j < radialCount; ++j)
        {
            const float rho = sqrt((j+.5f)/radialCount);
            const float r = radius*rho;
            const float cosTheta = sqrt(1.0f-r*r);
            [loop] for (uint k = 0; k < azimuthCount; ++k)
            {
                const float phi = 2.0f*Pi*(k+.5f)/azimuthCount;
                const float3 radial = u*cos(phi)+v*sin(phi);
                const float3 ray = centre*cosTheta+r*radial;
                const float weight = PixelWeight(ray, pix)/samples;
                if (!(weight > 0.0f))
                    continue;
                unoccludedFraction += weight;
                const Segment path = BoundedSegment(a, (RayPoint)0, ray, 1e30f).span;
                if (path.ground)
                    continue;
                const float reflection = lunar ? MoonCosine(centre, radial, rho, radius, cosTheta, MoonLighting.xyz) : 1.0f;
                const float measure = weight/cosTheta*reflection;
                visibleFraction += weight;
                visibleMeasure += measure;
                accumulated += measure*exp(-TailSample(a, 0.0f, path.exit));
            }
        }
        const float scale = projected/PixelSolidAngle(pix.y);
        value.radiance = float4(radiance*accumulated*scale, visibleFraction);
        value.solar = float4(radiance*visibleMeasure*scale, unoccludedFraction);
    }
    Outputs[Offset+lane] = value;
}

[numthreads(32,1,1)]
void DrawSolarDisk(uint3 id : SV_DispatchThreadID) { DrawDisk(id.x, false); }

[numthreads(32,1,1)]
void DrawLunarDisk(uint3 id : SV_DispatchThreadID) { DrawDisk(id.x, true); }

[numthreads(32,1,1)]
void ComposeCelestialSky(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Count)
        return;
    const OutputRay sky = Outputs[id.x];
    const OutputRay disk = Outputs[Count+id.x];
    OutputRay value = (OutputRay)0;
    value.radiance = float4(sky.radiance.xyz+sky.solar.xyz+sky.interval.xyz, 1.0f);
    value.solar = float4(value.radiance.xyz+disk.radiance.xyz, 1.0f);
    value.transmission = sky.transmission;
    if (MoonDisk.w > 0.0f)
    {
        const OutputRay moonAir = Outputs[3*Count+id.x];
        const OutputRay moonDisk = Outputs[4*Count+id.x];
        value.interval = float4(moonAir.radiance.xyz+moonAir.solar.xyz+moonAir.interval.xyz, 1.0f);
        value.solar.xyz += value.interval.xyz+moonDisk.radiance.xyz;
    }
    if (Disk.w > 0.0f)
        value.solar.xyz += Outputs[5*Count+id.x].radiance.xyz;
    Outputs[Offset+id.x] = value;
}

[numthreads(32,1,1)]
void DrawStars(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Count)
        return;
    const uint2 range = StarRanges[id.x];
    const InputRay atmosphere = Inputs[0];
    const float moonCosine = sqrt(1.0f-MoonDisk.w*MoonDisk.w);
    float3 sum = 0.0f;
    float vacuum = 0.0f, blocked = 0.0f;
    [loop] for (uint i = 0; i < range.y; ++i)
    {
        const float4 star = FrameStars[range.x+i];
        if (dot(normalize(star.xyz), MoonDisk.xyz) >= moonCosine)
        {
            blocked += star.w;
            continue;
        }
        const Segment path = BoundedSegment(atmosphere, (RayPoint)0, star.xyz, 1e30f).span;
        if (path.ground)
            continue;
        vacuum += star.w;
        sum += star.w*exp(-TailSample(atmosphere, 0.0f, path.exit));
    }
    // 3631 Jy для AB=0. Спектр постоянен по F_nu, а каналы транспорта измерены в F_lambda.
    const float3 wavelengthNm = float3(680.0f,550.0f,440.0f);
    const float3 zeroPoint = (3.631e-23f*299792458.0f*1.0e9f)/(wavelengthNm*wavelengthNm);
    const float3 scale = zeroPoint/PixelSolidAngle(id.x/FrameWidth);
    OutputRay value = (OutputRay)0;
    value.radiance = float4(sum*scale*Disk.w, vacuum);
    value.solar = float4(vacuum*scale, blocked);
    Outputs[Offset+id.x] = value;
}

[numthreads(32,1,1)]
void LunarPortrait(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Count)
        return;
    const uint2 pixel = uint2(id.x%64, id.x/64);
    const float3 centre = normalize(MoonDisk.xyz);
    const float3 u = DiskTangent(centre), v = cross(centre, u);
    float incidence = 0.0f, coverage = 0.0f;
    [unroll] for (uint y = 0; y < 4; ++y)
        [unroll] for (uint x = 0; x < 4; ++x)
        {
            const float2 uv = ((float2(pixel)+(float2(x,y)+.5f)*.25f)/32.0f-1.0f)*1.12f;
            const float rho = length(uv);
            if (rho <= 1.0f)
            {
                const float3 radial = (uv.x*u-uv.y*v)/max(rho, 1e-6f);
                const float s = rho*MoonDisk.w;
                incidence += MoonCosine(centre, radial, rho, MoonDisk.w, sqrt(1-s*s), MoonLighting.xyz);
                coverage += 1.0f;
            }
        }
    OutputRay value = (OutputRay)0;
    value.radiance = float4(Inputs[0].irradiance.xyz*(MoonLighting.w/Pi)*incidence/16.0f, coverage/16.0f);
    Outputs[Offset+id.x] = value;
}
