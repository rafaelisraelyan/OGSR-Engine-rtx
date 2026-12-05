#ifndef OGSR_DENOISE_TYPES
#define OGSR_DENOISE_TYPES
struct MediumSample
{
    float4 L;           // xyz — совместный перенос, w — диагностический cloud tau
    float4 T;           // xyz — пропускание среды, w — признак поверхности
    float4 layers;      // средняя глубина low/high и оптическая толщина low/high
    float4 boundary;   // xyz — текущая радиация поверхности, w — дальняя граница луча
};
#endif

#ifdef OGSR_DENOISE_TRACE
cbuffer CloudSequence : register(b8)
{
    uint SamplingMode, SequenceIndex, SequenceSeed, FaultInjection;
};
// В view эти регистры свободны. Дисковый проход привязывает их заново.
RWStructuredBuffer<MediumSample> RawMediumWrite : register(u5);
ByteAddressBuffer StbnRanks : register(t8);

uint CloudSequenceHash(uint value)
{
    value = (value ^ (value >> 16)) * 0x7feb352du;
    value = (value ^ (value >> 15)) * 0x846ca68bu;
    return value ^ (value >> 16);
}

float CloudCellPhase(uint2 pixel, uint cell)
{
    if (SamplingMode == 1u)
    {
        const uint scramble = CloudSequenceHash(pixel.x ^ CloudSequenceHash(pixel.y) ^
            CloudSequenceHash(cell + 31337u) ^ CloudSequenceHash(SequenceSeed));
        return (float((reversebits(SequenceIndex) ^ scramble) >> 9) + 0.5f) * (1.0f / 8388608.0f);
    }
    if (SamplingMode == 2u)
    {
        // Единый для кадра и ячейки перенос сохраняет XY спектр и временной цикл.
        const uint shift = CloudSequenceHash(cell ^ CloudSequenceHash(SequenceSeed));
        const uint3 at = (uint3(pixel, SequenceIndex) + uint3(shift, shift >> 8, shift >> 16)) & 31u;
        const uint address = (at.z * 32u + at.y) * 32u + at.x;
        const uint rank = (StbnRanks.Load(address & ~3u) >> (8u * (address & 3u))) & 255u;
        return (float(rank) + 0.5f) / 256.0f;
    }
    return 0.5f;
}
#endif
