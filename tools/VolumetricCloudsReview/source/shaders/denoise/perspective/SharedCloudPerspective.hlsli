cbuffer PerspectiveOptions : register(b7)
{
    float4 PerspectiveRight;   // XYZ, tan(horizontal FOV / 2).
    float4 PerspectiveUp;      // XYZ, tan(vertical FOV / 2).
    float4 PerspectiveForward; // XYZ, unused.
    uint PerspectiveMode;
};

float3 PerspectiveRay(uint2 pixel, uint2 extent, float3 forward)
{
    // Для центрального луча forward уже задан владельцем проекции.
    // Повторная FP32-нормализация меняет представление общего луча.
    if (all(2u * pixel + 1u == extent))
        return forward;
    const float2 size = float2(extent);
    // Сначала вычитаем целый центр пикселя, чтобы избежать потери
    // значащих битов при последующем вычитании 1 в NDC.
    precise float2 ndc = (float2(2u * pixel + 1u) - size) / size;
    precise float3 axis = forward + ndc.x * PerspectiveRight.w * PerspectiveRight.xyz
                                  - ndc.y * PerspectiveUp.w * PerspectiveUp.xyz;
    return normalize(axis);
}

float3 SharedPrimaryDirection(uint2 pixel)
{
    if (PerspectiveMode == 1)
        return PerspectiveRay(pixel, uint2(FrameWidth, FrameHeight), PerspectiveForward.xyz);
    const float3 legacyDirection = CelestialDirection(pixel);
    if (PerspectiveMode == 3)
        return PerspectiveRay(uint2(0,0), uint2(1,1), legacyDirection);
    return legacyDirection;
}
