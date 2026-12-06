#pragma once

namespace gamehud12
{
// Материал для forward HUD. Формы BRDF соответствуют OGSR R4,
// без зависимости от world G-buffer, истории exposure и экранных эффектов.
inline constexpr char kMaterialLightingHlsl[] = R"(
#if OGSR_DX12_HUD_MATERIAL
// t7 уже объявлен как Texture2D HemiLightmap. У HUD нет lmap,
// этот слот содержит s_bumpX. t20 переиспользуется вне water section.
Texture2D HudBump : register(t20);
SamplerState HudBaseSampler : register(s6);
TextureCube HudEnvironmentA : register(t18);
TextureCube HudEnvironmentB : register(t19);
cbuffer HudMaterialEnvironment : register(b9)
{
    float HudRoughnessPower;
    float HudParallaxHeight;
    float HudEnvironmentBlend;
    uint HudEnvironmentReady;
};

float4 HudBaseColor(PSInput input, float2 uv)
{
    return BaseColor.SampleBias(HudBaseSampler, uv, input.hudMaterial.y);
}

float3 HudGammaDecode(float3 encoded)
{
    return pow(max(0.0f, encoded), 2.2f);
}

float2 HudMaterialUv(PSInput input, float3 viewDirection)
{
    if ((TextureMode & 8388608u) == 0 || input.hudTangent.w <= 0.0f || input.hudBitangent.w <= 0.0f)
        return input.uv;
    const float height = HemiLightmap.SampleBias(HudBaseSampler, input.uv, input.hudMaterial.y).w;
    const float3 eye = SafeDirection(float3(dot(viewDirection, input.hudTangent.xyz),
        dot(viewDirection, input.hudBitangent.xyz), dot(viewDirection, input.hudRawNormal)));
    return input.uv + (height - 0.5f) * HudParallaxHeight * eye.xy;
}

float3 HudShadingNormal(PSInput input, float3 geometricNormal, float2 uv, bool flipNormal, out float gloss)
{
    gloss = (TextureMode & 16777216u) != 0 ? 2.0f / 255.0f : 0.0f;
    if ((TextureMode & 4194304u) == 0)
        return geometricNormal;
    const float4 encoded = HudBump.SampleBias(HudBaseSampler, uv, input.hudMaterial.y);
    gloss = encoded.x;
    if (input.hudTangent.w <= 0.0f || input.hudBitangent.w <= 0.0f)
        return geometricNormal;

    // OGSR sload: WZY содержит XYZ normal, X содержит gloss.
    // deffer_base_hud_bump добавляет единицу к Z до world-space TBN.
    const float3 tangentNormal = 2.0f * encoded.wzy - float3(1.0f, 1.0f, 0.0f);
    const float3 mapped = SafeDirection(input.hudTangent.xyz * tangentNormal.x +
        input.hudBitangent.xyz * tangentNormal.y + input.hudRawNormal * tangentNormal.z);
    return dot(mapped, mapped) > 0.0f ? (flipNormal ? -mapped : mapped) : geometricNormal;
}

HudMaterialShading ReadHudMaterial(float3 encodedAlbedo, float gloss, float material, float3 view)
{
    const float3 luminance = float3(0.2125f, 0.7154f, 0.0721f);
    const float luma = dot(encodedAlbedo, luminance);
    const float boost = lerp(0.5f, 1.0f - luma, 0.1f);
    const float3 albedo = boost <= 0.5f ?
        encodedAlbedo - (1.0f - 2.0f * boost) * encodedAlbedo * (1.0f - encodedAlbedo) :
        encodedAlbedo + (2.0f * boost - 1.0f) * (sqrt(encodedAlbedo) - encodedAlbedo);
    const float3 screened = 1.0f - (1.0f - albedo) * (1.0f - albedo);
    const float3 metallicAlbedo = screened -
        lerp(dot(albedo, luminance).xxx, albedo, 0.5f);
    const float metalThreshold = pow(0.125f, exp2(max(0.0f, material - 0.125f)));
    const float metal = material > 0.751f ?
        saturate((gloss - metalThreshold * 0.1f) / (metalThreshold * 1.8f)) : 0.0f;

    HudMaterialShading result;
    result.albedo = saturate(lerp(HudGammaDecode(albedo), HudGammaDecode(metallicAlbedo), metal));
    const float specular = 0.01f * exp2((2.0f * saturate(material * 1.425f) - 1.0f) +
                                      (2.0f * sqrt(gloss) - 1.0f));
    result.f0 = saturate(lerp(specular.xxx, HudGammaDecode(albedo), metal));
    result.view = view;
    const float perceptualRoughness = pow(lerp(1.0f, 0.5f, pow(gloss, 1.0f - 0.25f * metal)), HudRoughnessPower);
    result.roughness = max(0.01f, saturate(perceptualRoughness * perceptualRoughness));
    result.flora = abs(material - 0.15f) <= 0.04f;
    return result;
}

float3 HudDirectResponse(HudMaterialShading material, float3 normal, float3 lightDirection)
{
    const float nDotL = saturate(dot(normal, lightDirection));
    if (nDotL <= 0.0f)
        return 0.0f;
    const float3 halfVector = SafeDirection(material.view + lightDirection);
    const float nDotV = max(1.0e-5f, saturate(dot(normal, material.view)));
    const float nDotH = saturate(dot(normal, halfVector));
    const float vDotH = saturate(dot(material.view, halfVector));
    const float rough = material.roughness;
    const float fd90 = 0.5f + 2.0f * vDotH * vDotH * rough;
    const float3 diffuse = material.albedo * (lerp(1.0f, fd90, pow(1.0f - nDotL, 5.0f)) *
                                             lerp(1.0f, fd90, pow(1.0f - nDotV, 5.0f)));
    const float a = rough * rough;
    const float a2 = a * a;
    const float denom = nDotH * nDotH * (a2 - 1.0f) + 1.0f;
    const float distributionTimesPi = a2 / max(1.0e-12f, denom * denom);
    const float visibility = 0.5f / max(1.0e-6f,
        nDotL * (nDotV * (1.0f - a) + a) + nDotV * (nDotL * (1.0f - a) + a));
    const float3 fresnel = lerp(material.f0, saturate(50.0f * material.f0), pow(1.0f - vDotH, 5.0f));
    const float horizon = saturate(2.0f * nDotV);
    return (diffuse + distributionTimesPi * visibility * fresnel * horizon * horizon) * nDotL * nDotL;
}

float3 HudEnvironmentSample(float3 direction, float mip)
{
    return lerp(HudEnvironmentA.SampleLevel(BaseSampler, direction, mip).rgb,
        HudEnvironmentB.SampleLevel(BaseSampler, direction, mip).rgb, HudEnvironmentBlend);
}

float3 HudRemapEnvironment(float3 direction)
{
    const float3 axes = abs(direction);
    direction /= max(1.0e-5f, max(axes.x, max(axes.y, axes.z)));
    if (direction.y < 0.999f)
        direction.y = direction.y * 2.0f - 1.0f;
    return SafeDirection(direction);
}

float3 HudIndirectResponse(HudMaterialShading material, float3 normal, float bakedHemi, out float3 specular)
{
    // Ambient и hemi остаются в R4 encoding до суммирования.
    const float weight = HemiColor.w > 0.0f ? saturate(bakedHemi) : 0.0f;
    float3 diffuseInput = max(0.0f, HemiColor.rgb) * weight;
    float3 specularInput = diffuseInput;
    if (HudEnvironmentReady != 0u)
    {
        const float3 n = HudRemapEnvironment(normal);
        const float3 weights = normal * normal;
        const float epsilon = 0.001f;
        diffuseInput *= weights.x * HudEnvironmentSample(float3(n.x, epsilon, epsilon), 6.0f) +
            weights.y * HudEnvironmentSample(float3(epsilon, n.y, epsilon), 6.0f) +
            weights.z * HudEnvironmentSample(float3(epsilon, epsilon, n.z), 6.0f);
        const float smoothness = saturate(1.0f - material.roughness);
        const float3 reflection = lerp(n, HudRemapEnvironment(reflect(-material.view, normal)),
            smoothness * (sqrt(smoothness) + material.roughness));
        specularInput *= HudEnvironmentSample(reflection, 6.0f * material.roughness);
    }

    const float nDotV = saturate(dot(normal, material.view));
    const float d0 = 0.97619f - 0.488095f * pow(1.0f - nDotV, 5.0f);
    const float d1 = 1.55754f + (-2.02221f + (2.56283f - 1.06244f * nDotV) * nDotV) * nDotV;
    const float4 roughCoeffs = material.roughness * float4(-1.0f, -0.0275f, -0.572f, 0.022f) +
        float4(1.0f, 0.0425f, 1.04f, -0.04f);
    const float ggxTerm = min(roughCoeffs.x * roughCoeffs.x, exp2(-9.28f * nDotV)) *
        roughCoeffs.x + roughCoeffs.y;
    const float2 spec = float2(-1.04f, 1.04f) * ggxTerm + roughCoeffs.zw;
    const float horizon = saturate(2.0f * nDotV);
    specular = material.flora ? 0.0f : HudGammaDecode(Ambient.rgb + specularInput) *
        (material.f0 * spec.x + saturate(50.0f * material.f0) * spec.y) * horizon * horizon;
    return material.albedo * HudGammaDecode(Ambient.rgb + diffuseInput) *
        lerp(d0, d1, material.roughness);
}
#endif
)";
}
