// Этот проход использует принятые плотность и шум, общую экстинкцию и
// один спектральный базис. Legacy CloudRayMarch остаётся отдельным entry.
#define OGSR_SHARED_CLOUD_TRANSPORT
#include "CelestialSky.hlsl"
#ifdef OGSR_VIEW_PERSPECTIVE
#include "SharedCloudPerspective.hlsli"
#endif

#define b0 b5
#define t0 t6
#define t1 t7
#define s0 s1
#define u0 u4
#ifdef OGSR_SHARED_CLOUD_TRANSITION
#include "CloudRayMarchTransition.hlsl"
#else
#include "CloudRayMarch.hlsl"
#endif
#undef b0
#undef t0
#undef t1
#undef s0
#undef u0

cbuffer SharedCloudOptions : register(b6)
{
    uint SharedCloudEnabled;
    uint CloudSteps;
    uint SharedAuditLane;
    uint SharedAuditCapacity;
};

#include "CloudDiversityHigh.hlsli"
#ifdef OGSR_DENOISE_TRACE
#include "CloudSampling.hlsli"
#endif

struct SharedIntegral
{
    float3 air, sun, moon, diffuse, tauAir;
    precise float tauCloud;
    uint sunSamples, moonSamples;
    uint trace, cells, auditOverflow;
    uint airSamples, cloudSamples;
#ifdef OGSR_DENOISE_TRACE
    float2 depthWeighted, layerTau;
#endif
};

struct SharedCloudGrid
{
    float2 supportKm, centerKm;
    uint count, left, right;
    bool high;
#ifdef OGSR_DENOISE_TRACE
    uint2 denoisePixel;
    bool denoiseGrid;
#endif
#ifdef OGSR_SHARED_CLOUD_TRANSITION
    TransitionMarch march;
#endif
};

SharedCloudGrid SharedCloudSpan(Segment air, float3 ray)
{
    SharedCloudGrid grid = (SharedCloudGrid)0;
    float lo, hi;
    const float capM = min(Shaping.y, air.exit * 1000.0f);
    const float y = CameraPosition().y;
    if (SharedCloudEnabled == 0 || DiversitySuppressLow() || !IntersectBoundedCloudSlab(y, ray.y, capM, VolumeBottom(), VolumeTop(), lo, hi))
        return grid;
    grid.supportKm = float2(max(air.entry, lo * .001f), min(air.exit, hi * .001f));
    if (grid.supportKm.y <= grid.supportKm.x)
        return grid;
    grid.count = CloudSteps;
    grid.centerKm = grid.supportKm;
#ifdef OGSR_SHARED_CLOUD_TRANSITION
    const float2 supportM = float2(max(lo, air.entry * 1000.0f), hi);
    grid.march = BuildTransitionMarch(supportM, (int)CloudSteps, y, ray.y, capM);
    grid.centerKm = clamp(grid.march.center * .001f, grid.supportKm.x, grid.supportKm.y);
    grid.left = (uint)grid.march.counts.x;
    grid.right = (uint)grid.march.counts.z;
    grid.count += grid.left + grid.right;
#endif
    return grid;
}

SharedCloudGrid DiversityHighGrid(Segment air, float3 raw)
{
    SharedCloudGrid grid = (SharedCloudGrid)0;
    if (!DiversityHighActive())
        return grid;
    // Согласуем метрику с PointAt и решаем пересечение сразу в единицах
    // интегратора. Высоты остаются в метрах, параметр отрезка в километрах.
    precise float rayLength = sqrt(dot(raw,raw));
    precise float metresPerKm = (raw.y * 1000.0f) / rayLength;
    float firstKm, lastKm;
    if (!IntersectBoundedCloudSlab(CameraPosition().y, metresPerKm, min(air.exit, DiversityHighCap / 1000.0f),
            DiversityHighBottom, DiversityHighTop, firstKm, lastKm))
        return grid;

    grid.supportKm = float2(max(air.entry, firstKm), min(air.exit, lastKm));
    if (grid.supportKm.y <= grid.supportKm.x)
        return grid;
    const float gridLength = grid.supportKm.y - grid.supportKm.x;
    grid.count = DiversityCameraSteps(gridLength, grid.centerKm.x);
    grid.centerKm.y = 1.0f;
    const float entryHeight = DiversityHighBottom-CameraPosition().y;
    [branch] if (raw.y > 0.0f && entryHeight > 0.0f && air.entry <= firstKm &&
        air.exit >= DiversityHighCap / 1000.0f)
    {
        // У перспективного луча длина упакованного вектора близка к 1.
        // Уточняем поправку к норме и вычисляем остаток в метрах до
        // округления координат сетки на дальности порядка 48 км.
        precise float x2 = raw.x*raw.x;
        precise float y2 = raw.y*raw.y;
        precise float lengthDelta = 0.5f*((mad(raw.z, raw.z, -1.0f) + x2) + y2);
        precise float clippedY = mad(DiversityHighCap, raw.y, -entryHeight) - entryHeight*lengthDelta;
        precise float physicalM = max(0.0f, min(clippedY,
            (DiversityHighTop-DiversityHighBottom)*(1.0f+lengthDelta))) / raw.y;
        grid.centerKm.y = physicalM / (1000.0f * gridLength);
    }
    grid.high = true;
    return grid;
}

float SharedCloudExtinction(float3 pointM)
{
    [branch] if (((uint)VisualFlags.w & 64u) != 0u)
        return 0.00061f;
    // Микшер перехода уже хранит sigma в density и выставляет extinction=1.
    return SampleCloudDensity(pointM) * max(LayerShape.w, 0.0f);
}

#ifdef OGSR_GROUND_SHADOW
#include "SharedGroundShadow.hlsli"
#endif

float SharedCloudEdge(SharedCloudGrid grid, uint edge)
{
    if (edge == 0)
        return grid.supportKm.x;
    if (edge == grid.count)
        return grid.supportKm.y;
    if (grid.high)
        return min(grid.supportKm.y, grid.supportKm.x + float(edge) * grid.centerKm.x);
#ifdef OGSR_SHARED_CLOUD_TRANSITION
    if (edge < grid.left || edge > grid.left + CloudSteps)
    {
        float lengthM;
        const float edgeM = TransitionSample(grid.march, (int)edge - 1, 1.0f, lengthM);
        const float2 limits = edge < grid.left ? float2(grid.supportKm.x, grid.centerKm.x) :
                                                float2(grid.centerKm.y, grid.supportKm.y);
        return clamp(edgeM * .001f, limits.x, limits.y);
    }
#endif
    return lerp(grid.centerKm.x, grid.centerKm.y, float(edge - grid.left) / CloudSteps);
}

struct SharedCloudCell
{
    float loKm, hiKm, sampleKm, sigmaPerKm;
};

SharedCloudCell SharedCloudCellAt(SharedCloudGrid grid, uint index, float3 ray)
{
    SharedCloudCell cell;
    cell.loKm = SharedCloudEdge(grid,index);
    cell.hiKm = SharedCloudEdge(grid,index+1);
    cell.sampleKm = (cell.loKm+cell.hiKm)*.5f;
#ifdef OGSR_DENOISE_TRACE
    [branch] if (grid.denoiseGrid && SamplingMode != 0u && cell.hiKm > cell.loKm)
        cell.sampleKm = clamp(lerp(cell.loKm,cell.hiKm,CloudCellPhase(grid.denoisePixel,index)),cell.loKm,cell.hiKm);
#endif
    cell.sigmaPerKm = 0;
    if (cell.hiKm > cell.loKm)
    {
        const RayPoint location = PointAt(ray,cell.sampleKm);
        const float3 pointM = CameraPosition()+location.axis*(location.parameter*1000.0f);
        [branch] if (grid.high)
            cell.sigmaPerKm = DiversityHighExtinction(pointM)*(1000.0f*grid.centerKm.y);
        else
            cell.sigmaPerKm = SharedCloudExtinction(pointM)*1000.0f;
    }
    return cell;
}

float SharedCloudViewTau(InputRay a, float3 raw, out uint densitySamples)
{
    const Segment air = BoundedSegment(a, (RayPoint)0, raw, 1e30f).span;
    const SharedCloudGrid grid = SharedCloudSpan(air,normalize(raw));
    float tau = 0.0f;
    densitySamples = 0;
    [loop] for (uint i = 0; i < grid.count; ++i)
    {
        const SharedCloudCell cell = SharedCloudCellAt(grid,i,raw);
        densitySamples += cell.hiKm > cell.loKm ? 1 : 0;
        tau += cell.sigmaPerKm * (cell.hiKm-cell.loKm);
    }
    const SharedCloudGrid high = DiversityHighGrid(air, raw);
    [loop] for (uint j = 0; j < high.count; ++j)
    {
        const SharedCloudCell cell = SharedCloudCellAt(high,j,raw);
        densitySamples += cell.hiKm > cell.loKm ? 1 : 0;
        tau += cell.sigmaPerKm * (cell.hiKm-cell.loKm);
    }
    return tau;
}

float SharedCloudViewTau(InputRay a, float3 raw)
{
    uint unused;
    return SharedCloudViewTau(a,raw,unused);
}

float CloudShadowDepth(float3 pointM, float3 toLight, inout uint samples)
{
    float t0, t1;
    float high = 0.0f;
    [branch] if (((uint)VisualFlags.w & 8u) == 0u)
        high = DiversityHighDepth(pointM, toLight, DiversityHighCap, DiversityHighLightSteps, samples);
    if (DiversitySuppressLow() || !IntersectBoundedCloudSlab(pointM.y, toLight.y, max(Lighting.x, 1.0f),
        VolumeBottom(), VolumeTop(), t0, t1))
        return high;
    const int steps = clamp((int)Lighting.y, 1, 16);
    float tau = 0.0f;
#ifdef OGSR_SHARED_CLOUD_TRANSITION
    const TransitionMarch march = BuildTransitionMarch(float2(t0,t1), steps, pointM.y, toLight.y, max(Lighting.x, 1.0f));
    const int count = march.counts.x + march.counts.y + march.counts.z;
    [loop] for (int i = 0; i < count; ++i)
    {
        float stepLength;
        const float t = TransitionSample(march, i, .5f, stepLength);
        tau += SharedCloudExtinction(pointM + toLight*t) * stepLength;
    }
    samples += count;
#else
    const float ds = (t1-t0)/steps;
    [loop] for (int i = 0; i < steps; ++i)
        tau += SharedCloudExtinction(pointM + toLight*(t0+(float(i)+.5f)*ds))*ds;
    samples += steps;
#endif
    return tau + high;
}

float3 CloudDirect(InputRay a, RayPoint location, float3 pointM, float3 ray, inout uint samples)
{
    const float3 toLight = normalize(a.sun.xyz);
    const Segment light = BoundedSegment(a, location, toLight, 1e30f).span;
    if (light.ground || !any(a.irradiance.xyz > 0.0f))
        return 0.0f;
    const float3 tAir = exp(-TailSample(a, location.axis*location.parameter, light.exit));
    const float tCloud = exp(-CloudShadowDepth(pointM, toLight, samples));
    const float phase = HenyeyGreenstein(dot(ray,toLight), AmbientColorAnisotropy.w);
    return a.irradiance.xyz*tAir*tCloud*phase;
}

struct SharedLighting
{
    float3 toSun, toMoon;
    float2 phaseSun, phaseMoon;
};

float3 SharedSkyIncident(InputRay solar, InputRay lunar, SharedLighting lighting, float3 p)
{
    return MultipleIncident(solar,p,lighting.toSun)*solar.irradiance.xyz +
           MultipleIncident(lunar,p,lighting.toMoon)*lunar.irradiance.xyz;
}

struct SharedAirCoefficients
{
    float3 sigma, source;
};

SharedAirCoefficients SharedAirAt(InputRay solar, InputRay lunar, SharedLighting lighting, RayPoint location)
{
    const float3 p = location.axis*location.parameter;
    const float3 rho = Densities(solar,p);
    const float3 scatterR = rho.x*solar.rayleigh.xyz, scatterM = (rho.y*solar.mie.x*solar.mie.y).xxx;
    const float3 primary =
        (scatterR*lighting.phaseSun.x+scatterM*lighting.phaseSun.y)*DirectIncident(solar,location,lighting.toSun)*solar.irradiance.xyz +
        (scatterR*lighting.phaseMoon.x+scatterM*lighting.phaseMoon.y)*DirectIncident(lunar,location,lighting.toMoon)*lunar.irradiance.xyz;
    SharedAirCoefficients cell;
    cell.sigma = Extinction(solar,rho);
    cell.source = primary+(scatterR+scatterM)*SharedSkyIncident(solar,lunar,lighting,p);
    return cell;
}

struct SharedCloudCoefficients
{
    float sigma;
    float3 sun, moon, diffuse;
};

SharedCloudCoefficients SharedCloudAt(InputRay solar, InputRay lunar, SharedLighting lighting,
    float3 ray, SharedCloudCell cell, inout SharedIntegral result)
{
    SharedCloudCoefficients value = (SharedCloudCoefficients)0;
    value.sigma = cell.sigmaPerKm;
    if (value.sigma > 0)
    {
        const RayPoint location = PointAt(ray,cell.sampleKm);
        const float3 p = location.axis*location.parameter;
        const float3 pointM = CameraPosition()+location.axis*(location.parameter*1000.0f);
        value.sun = value.sigma*CloudDirect(solar,location,pointM,ray,result.sunSamples);
        value.moon = value.sigma*CloudDirect(lunar,location,pointM,ray,result.moonSamples);
        value.diffuse = value.sigma*SharedSkyIncident(solar,lunar,lighting,p);
    }
    return value;
}

void IntegrateSharedCell(float lo, float hi, SharedAirCoefficients air, SharedCloudCoefficients cloud,
    inout SharedIntegral result)
{
    const float ds = hi-lo;
    const float3 weight = exp(-(result.tauAir+result.tauCloud))*CellIntegral(air.sigma+cloud.sigma,ds);
    result.air += weight*air.source;
    result.sun += weight*cloud.sun;
    result.moon += weight*cloud.moon;
    result.diffuse += weight*cloud.diffuse;
    result.tauAir += air.sigma*ds;
    result.tauCloud += cloud.sigma*ds;
    if (result.trace != 0)
    {
        if (result.cells < SharedAuditCapacity)
        {
            const uint row = 6*Count + 1 + 2*result.cells;
            OutputRay sample;
            sample.radiance = float4(air.sigma,ds);
            sample.transmission = float4(air.source,cloud.sigma);
            sample.solar = float4(cloud.sun,lo);
            sample.interval = float4(cloud.moon,hi);
            Outputs[row] = sample;
            sample = (OutputRay)0;
            sample.radiance = float4(cloud.diffuse,0);
            Outputs[row+1] = sample;
            ++result.cells;
        }
        else
            result.auditOverflow = 1;
    }
}

struct SharedCloudCursor
{
    uint index;
    bool loaded;
    SharedCloudCell cell;
    SharedCloudCoefficients coefficients;
};

SharedCloudCoefficients AdvanceCloudCursor(InputRay solar, InputRay lunar,
    SharedLighting lighting, float3 ray, float position, float edge, SharedCloudGrid grid,
    inout SharedCloudCursor cursor, inout float end, inout SharedIntegral result)
{
    [loop] while (cursor.index < grid.count)
    {
        if (!cursor.loaded)
        {
            if (edge <= grid.supportKm.x)
                break;
            cursor.cell = SharedCloudCellAt(grid,cursor.index,ray);
            if (cursor.cell.hiKm > position)
            {
                cursor.coefficients = SharedCloudAt(solar,lunar,lighting,ray,cursor.cell,result);
                cursor.loaded = true;
#ifdef OGSR_DENOISE_TRACE
                const float tau = cursor.cell.sigmaPerKm * max(cursor.cell.hiKm - max(position,cursor.cell.loKm),0.0f);
                const float2 byLayer = grid.high ? float2(0.0f,tau) : float2(tau,0.0f);
                result.layerTau += byLayer;
                result.depthWeighted += byLayer * cursor.cell.sampleKm;
#endif
                result.cloudSamples += cursor.cell.hiKm > cursor.cell.loKm ? 1 : 0;
            }
        }
        if (cursor.loaded && cursor.cell.hiKm > position)
        {
            if (position >= cursor.cell.loKm)
            {
                end = min(end, cursor.cell.hiKm);
                return cursor.coefficients;
            }
            end = min(end, cursor.cell.loKm);
            break;
        }
        ++cursor.index;
        cursor.loaded = false;
    }
    return (SharedCloudCoefficients)0;
}

void SharedSpan(InputRay solar, InputRay lunar, SharedLighting lighting, float3 ray, float lo, float hi,
    SharedCloudGrid grid, SharedCloudGrid highGrid, bool denseAtStart, inout SharedCloudCursor cursor,
    inout SharedCloudCursor highCursor, inout SharedIntegral result)
{
    float previous = lo;
    [loop] for (uint i = 1; i <= ViewSteps && hi > lo; ++i)
    {
        const float edge = i == ViewSteps ? hi : SampleEdge(lo,hi,float(i)/ViewSteps,denseAtStart);
        if (edge <= previous)
            continue;
        const SharedAirCoefficients air = SharedAirAt(solar,lunar,lighting,PointAt(ray,(previous+edge)*.5f));
        ++result.airSamples;
        float position = previous;
        // Пересекаем ячейки, сохраняя коэффициенты и точки выборки обеих сеток.
        [loop] while (position < edge)
        {
            float end = edge;
            SharedCloudCoefficients cloud = (SharedCloudCoefficients)0;
            const uint layerCount = highGrid.count != 0 ? 2u : 1u;
            [loop] for (uint layer = 0; layer < layerCount; ++layer)
            {
                SharedCloudGrid activeGrid = grid;
                SharedCloudCursor activeCursor = cursor;
                if (layer != 0)
                {
                    activeGrid = highGrid;
                    activeCursor = highCursor;
                }
                const SharedCloudCoefficients medium = AdvanceCloudCursor(solar,lunar,lighting,ray,position,edge,
                    activeGrid,activeCursor,end,result);
                if (layer == 0)
                    cursor = activeCursor;
                else
                    highCursor = activeCursor;
                cloud.sigma += medium.sigma;
                cloud.sun += medium.sun;
                cloud.moon += medium.moon;
                cloud.diffuse += medium.diffuse;
            }
            IntegrateSharedCell(position,end,air,cloud,result);
            position = end;
        }
        previous = edge;
    }
}

void IntegrateSharedRay(InputRay solar, InputRay lunar, float3 ray, Segment span, SharedCloudGrid grid,
    SharedCloudGrid highGrid, inout SharedIntegral result)
{
    const float lo = span.entry, hi = span.exit;
    const float3 unitRay = normalize(ray);
    SharedLighting lighting;
    lighting.toSun = normalize(solar.sun.xyz);
    lighting.toMoon = normalize(lunar.sun.xyz);
    lighting.phaseSun = PhasePair(dot(ray,lighting.toSun),solar.sun.w);
    lighting.phaseMoon = PhasePair(dot(ray,lighting.toMoon),solar.sun.w);
    float edges[6];
    edges[0] = clamp(-RadialDot(solar, 0.0f, unitRay), lo, hi);
    [unroll] for (uint source = 0; source < 2; ++source)
    {
        const float3 toSource = source == 0 ? lighting.toSun : lighting.toMoon;
        const float3 projected = unitRay-toSource*dot(unitRay,toSource);
        const float radius = solar.planet.x+solar.planet.z;
        const float radiusToSource = radius*toSource.y;
        const float c = RadialDelta(solar,0.0f,0.0f)-radiusToSource*radiusToSource;
        float nearRoot, farRoot;
        const bool hit = Roots(dot(projected,projected),radius*projected.y,c,nearRoot,farRoot);
        edges[1+2*source] = hit ? clamp(nearRoot,lo,hi) : hi;
        edges[2+2*source] = hit ? clamp(farRoot,lo,hi) : hi;
    }
    edges[5] = hi;
    // Воздушная сетка определяется атмосферой и геометрией двух источников.
    [unroll] for (uint left = 0; left < 5; ++left)
        [unroll] for (uint next = left+1; next < 6; ++next)
        {
            const float low = min(edges[left],edges[next]);
            edges[next] = max(edges[left],edges[next]);
            edges[left] = low;
        }
    float previous = lo;
    SharedCloudCursor cursor = (SharedCloudCursor)0;
    SharedCloudCursor highCursor = (SharedCloudCursor)0;
    [loop] for (uint segment = 0; segment < 6; ++segment)
    {
        const float end = edges[segment];
        const bool descending = RadialDot(solar, unitRay*((previous+end)*.5f), unitRay) < 0.0f;
        SharedSpan(solar,lunar,lighting,ray,previous,end,grid,highGrid,!descending,cursor,highCursor,result);
        previous = end;
    }
}

[numthreads(32,1,1)]
void RenderSharedCloud(uint3 id : SV_DispatchThreadID)
{
#ifdef OGSR_VIEW_FRONTEND
    // В этом проходе SunSteps свободен. Коды 1–4 выбирают фазу.
    if (SunSteps != 0)
    {
        const uint phase = SunSteps - 1;
        const uint px = phase & 1;
        const uint py = phase >> 1;
        const uint columns = (FrameWidth + 1 - px) / 2;
        const uint rows = (FrameHeight + 1 - py) / 2;
        if (id.x >= columns * rows)
            return;
        const uint x = 2 * (id.x % columns) + px;
        const uint y = 2 * (id.x / columns) + py;
        id.x = y * FrameWidth + x;
    }
#endif
    if (id.x >= Count)
        return;
    const InputRay solar = Inputs[0], lunar = Inputs[1];
    const uint2 pixel = uint2(id.x%FrameWidth,id.x/FrameWidth);
#ifdef OGSR_VIEW_PERSPECTIVE
    const float3 ray = SharedPrimaryDirection(pixel);
#else
    const float3 ray = CelestialDirection(pixel);
#endif
    const Segment air = BoundedSegment(solar,(RayPoint)0,ray,1e30f).span;
    SharedIntegral result = (SharedIntegral)0;
    result.trace = id.x == SharedAuditLane ? 1 : 0;
    float3 transmission = 1.0f;
    SharedCloudGrid grid = SharedCloudSpan(air,normalize(ray));
#ifdef OGSR_DENOISE_TRACE
    grid.denoiseGrid = true;
    grid.denoisePixel = uint2(id.x%FrameWidth,id.x/FrameWidth);
    float3 mediumL = 0, receiverL = 0;
#endif
    const SharedCloudGrid highGrid = DiversityHighGrid(air,ray);
    const bool inCloudSlab = grid.count != 0 || highGrid.count != 0;
#ifdef OGSR_GROUND_SHADOW
    OutputRay groundDiagnostic = EmptyGroundDiagnostic(air.ground, air.ground ? GroundCloudOff : GroundSky);
#endif
    if (SharedCloudEnabled != 0)
    {
        IntegrateSharedRay(solar,lunar,ray,air,grid,highGrid,result);
        transmission = exp(-(result.tauAir+result.tauCloud));
#ifdef OGSR_DENOISE_TRACE
        mediumL = result.air + (result.sun+result.moon+result.diffuse);
#endif
        if (air.ground)
        {
            const RayPoint ground = PointAt(ray,air.exit);
#ifdef OGSR_GROUND_SHADOW
            const float3 toSun = normalize(solar.sun.xyz);
            const float3 directSun = GroundDirect(solar,ground,toSun)*solar.irradiance.xyz;
            const float3 shadowedSun = AttenuateGroundSolar(solar,ground,ray,toSun,directSun,transmission,groundDiagnostic);
            const float3 boundary = shadowedSun + GroundDirect(lunar,ground,normalize(lunar.sun.xyz))*lunar.irradiance.xyz;
            result.air += transmission*boundary;
#ifdef OGSR_DENOISE_TRACE
            receiverL = boundary;
#endif
#else
            const float3 boundary = GroundDirect(solar,ground,normalize(solar.sun.xyz))*solar.irradiance.xyz +
                GroundDirect(lunar,ground,normalize(lunar.sun.xyz))*lunar.irradiance.xyz;
            result.air += transmission*boundary;
#ifdef OGSR_DENOISE_TRACE
            receiverL = boundary;
#endif
#endif
        }
    }
    else
    {
        const OutputRay s = TraceSky(solar,ray,air), m = TraceSky(lunar,ray,air);
        result.air = s.radiance.xyz+s.solar.xyz+s.interval.xyz+m.radiance.xyz+m.solar.xyz+m.interval.xyz;
        transmission = s.transmission.xyz;
        result.tauAir = -log(max(float3(1e-30f,1e-30f,1e-30f),transmission));
    }
    [branch] if (((uint)VisualFlags.w & 32u) != 0u && grid.count != 0)
    {
        const RayPoint location = PointAt(ray, (grid.supportKm.x + grid.supportKm.y) * 0.5f);
        const float3 world = CameraPosition() + location.axis * (location.parameter * 1000.0f);
        CloudDensityDebug field;
        SampleCloudDensityInternal(world, field);
        result.air = CloudTypeWeights(field.typeValue) * sqrt(saturate(field.coverage)) * 1.6f;
        result.sun = result.moon = result.diffuse = 0.0f;
    }
    OutputRay value;
#ifdef OGSR_DENOISE_TRACE
    MediumSample raw;
    raw.L = float4(SharedCloudEnabled != 0 ? mediumL : result.air,result.tauCloud);
    raw.T = float4(transmission,air.ground ? 1.0f : 0.0f);
    raw.layers = float4(result.depthWeighted / max(result.layerTau,1e-20f),result.layerTau);
    raw.boundary = float4(receiverL,air.exit);
    if (FaultInjection == 3u && id.x == Count/2u)
        raw.L.x = asfloat(0x7fc00000u);
    RawMediumWrite[id.x] = raw;
#endif
    value.radiance = float4(result.air,1);
    value.transmission = float4(transmission,air.ground ? 1.0f : 0.0f);
    value.solar = float4(result.sun+result.moon+result.diffuse,result.tauCloud);
    value.interval = float4(result.tauAir,inCloudSlab ? 1.0f : 0.0f);
    Outputs[id.x] = value;
    value.radiance = float4(result.sun, result.sunSamples);
    value.transmission = float4(result.moon, result.moonSamples);
    value.solar = float4(result.diffuse, result.cloudSamples);
    value.interval = float4(ray, result.airSamples);
    Outputs[4*Count+id.x] = value;
#ifdef OGSR_GROUND_SHADOW
    Outputs[2*Count+id.x] = groundDiagnostic;
#endif
    if (result.trace != 0)
    {
        value = (OutputRay)0;
        value.radiance = float4(id.x,result.cells,air.ground ? 1 : 0,result.auditOverflow);
        Outputs[6*Count] = value;
    }
}

[numthreads(32,1,1)]
void ComposeSharedCloud(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Count)
        return;
    const float3 air = Outputs[id.x].radiance.xyz;
    const float3 cloud = Outputs[id.x].solar.xyz;
    const float3 background = Outputs[Count+id.x].radiance.xyz +
        Outputs[2*Count+id.x].radiance.xyz + Outputs[3*Count+id.x].radiance.xyz;
    OutputRay value = (OutputRay)0;
    value.radiance = float4(air+cloud+background,1);
    value.transmission = Outputs[id.x].transmission;
    value.solar = float4(background,1);
    Outputs[5*Count+id.x] = value;
}

[numthreads(32,1,1)]
void SampleEndpointVisibility(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= Count)
        return;
    const float3 ray = CelestialDirection(uint2(id.x%FrameWidth,id.x/FrameWidth));
    const float3 pointM = CameraPosition() + ray*6000.0f;
    uint sunSamples = 0, moonSamples = 0;
    const float sky = exp(-SharedCloudViewTau(Inputs[0],ray));
    const float solar = exp(-CloudShadowDepth(pointM,normalize(Inputs[0].sun.xyz),sunSamples));
    const float lunar = exp(-CloudShadowDepth(pointM,normalize(Inputs[1].sun.xyz),moonSamples));
    const uint index = 5*Count+id.x;
    OutputRay value = Outputs[index];
    value.interval = float4(sky,solar,lunar,1);
    Outputs[index] = value;
}
