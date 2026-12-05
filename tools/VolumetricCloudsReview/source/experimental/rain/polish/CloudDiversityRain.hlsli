#ifndef OGSR_CLOUD_DIVERSITY_RAIN_INCLUDED
#define OGSR_CLOUD_DIVERSITY_RAIN_INCLUDED

// 4 — фронт, 5 — глубокая конвекция, 6 — разорванное поле.
// Плотность вычисляется в мировом объёме для всех направлений переноса.
float DiversityRainDensity(float3 world, float3 wind, float bottom, float top,
    float multiplier, float mode, out CloudDensityDebug dbg)
{
    dbg = (CloudDensityDebug)0;
    if (world.y <= bottom || world.y >= top)
        return 0.0f;

    const bool convective = mode == 5.0f;
    const bool broken = mode == 6.0f;
    const float y = world.y - bottom;
    const float h = y / (top - bottom);
    const float2 xy = world.xz - wind.xz;
    const float2 front = float2(dot(xy,float2(0.85f,0.527f)),dot(xy,float2(-0.527f,0.85f)));
    const float4 region = NoiseTexture.SampleLevel(NoiseSampler,
        float3(xy.x / 33800.0f,0.39f,xy.y / 33800.0f)+float3(0.17f,0.0f,0.44f),0);
    const float2 lean = (float2(0.46f,0.23f) + (region.ga - 0.5f) * 0.70f) * y;
    const float2 curl = (region.bg - 0.5f) * (2600.0f * h * (1.0f-h));
    const float2 domain = (convective || broken ? xy : front) + lean + curl;
    const float3 p = float3(domain.x,y,domain.y);
    const float3 period = convective ? float3(13600,10400,13500) :
        broken ? float3(16100,4750,17200) : float3(29600,5000,12600);
    const float4 large = NoiseTexture.SampleLevel(NoiseSampler,p/period+float3(.34f,.15f,.72f),0);
    const float3 lobeP = p / float3(7100,4050,5700) + large.gba * 0.095f + float3(.49f,.02f,.38f);
    const float4 medium = NoiseTexture.SampleLevel(NoiseSampler,lobeP,0);
    const float bulk = dot(large.rb,float2(.40f,.60f));
    const float lobe = dot(medium.rb,float2(.44f,.56f));
    const float signal = .67f * bulk + .33f * lobe;

    const float underside = .13f + (.43f * (large.g-.5f) + .19f * (lobe-.5f));
    const float high = convective ? clamp(.63f+.68f*bulk+.20f*(region.r-.5f),.57f,.98f) :
        clamp(.76f+.58f*(bulk-.5f),.54f,.93f);
    const float profile = smoothstep(underside-.06f,underside+.11f,h) *
        (1.0f-smoothstep(high-(convective?.18f:.32f),high,h));
    const float cut = convective ? .55f-.12f*region.r + .10f*h :
        broken ? .57f-.17f*region.r + .12f*h : .30f+.17f*(1.0f-region.r);
    float body = profile * smoothstep(cut,cut+(convective?.18f:.25f),signal);
    if (convective)
    {
        // Сердцевина следует за отдельной глубокой ячейкой. Поднятая
        // подветренная часть расширяется, а нижняя остаётся локальной.
        const float2 offset = float2(1750.0f,7200.0f);
        const float2 local = xy - offset - floor((xy-offset)/19200.0f+0.5f)*19200.0f;
        const float2 core = local + (float2(0.27f,-0.13f) + (region.ga-.5f)*.31f)*y
            + (large.ga-.5f)*920.0f + curl;
        const float flare = smoothstep(.62f,.90f,h);
        const float radius = 1600.0f + 960.0f*large.r + 1220.0f*flare + 400.0f*lobe;
        const float metric = length((core + float2(-870.0f,360.0f)*flare)/float2(radius,radius*.81f));
        const float tower = 1.0f-smoothstep(.47f,1.12f,metric);
        body = profile * tower * smoothstep(.35f,.70f,signal+.28f*tower);
    }
    // Под основанием рваные фрагменты получают собственный высотный профиль.
    const float ragged = smoothstep(.52f,.78f,lobe+.13f*(large.a-.5f)) *
        smoothstep(.01f,.09f,h) * (1.0f-smoothstep(.11f,.26f,h)) *
        smoothstep(cut-.13f,cut+.12f,bulk) * (convective?.16f:.29f);
    const float shape = max(body,ragged);
    dbg.height=h;
    dbg.profile=profile;
    dbg.shaped=shape;
    dbg.macroR=region.r;
    dbg.midG=lobe;
    dbg.typeValue=convective?0.0f:1.0f;
    return saturate(shape * multiplier);
}

#endif
