#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <string>

namespace gameaux12
{
struct DetailPlacementBounds
{
    float minX = (std::numeric_limits<float>::max)(), maxX = -(std::numeric_limits<float>::max)();
    float minZ = minX, maxZ = maxX;

    void Include(float x, float z) noexcept
    {
        minX = (std::min)(minX, x);
        maxX = (std::max)(maxX, x);
        minZ = (std::min)(minZ, z);
        maxZ = (std::max)(maxZ, z);
    }

    bool InRange(float eyeX, float eyeZ, float fadeSquared) const noexcept
    {
        // Экстремумы взяты из готовых float-координат, включая jitter и округление.
        const float dx = (std::max)({0.0f, minX - eyeX, eyeX - maxX});
        const float dz = (std::max)({0.0f, minZ - eyeZ, eyeZ - maxZ});
        return dx * dx + dz * dz <= fadeSquared;
    }
};

// Геометрическое состояние placement вычисляется одинаково для color и
// shadow из одного eye и настроек кадра. Frustum camera сюда не входит:
// внекамерный caster остаётся кандидатом для теневой проекции.
enum class DetailGeometryCull { None, Invalid, Near, Distance, Lod };
struct DetailGeometryState
{
    float scale = 0.f;
    DetailGeometryCull cull = DetailGeometryCull::Invalid;
    bool Eligible() const noexcept { return cull == DetailGeometryCull::None; }
};

inline DetailGeometryState EvaluateDetailGeometry(float baseScale, float distanceSquared,
    float nearSquared, float fadeSquared, float modelRadius, float ssaDiscard,
    bool noScaleOnFade) noexcept
{
    if (!std::isfinite(baseScale) || baseScale <= 0.f ||
        !std::isfinite(distanceSquared) || distanceSquared < 0.f ||
        !std::isfinite(nearSquared) || nearSquared < 0.f ||
        !std::isfinite(fadeSquared) || fadeSquared <= 1.f ||
        !std::isfinite(modelRadius) || modelRadius < 0.f ||
        !std::isfinite(ssaDiscard) || ssaDiscard < 0.f)
        return {};
    if (distanceSquared < nearSquared)
        return {0.f, DetailGeometryCull::Near};
    if (distanceSquared >= fadeSquared)
        return {0.f, DetailGeometryCull::Distance};
    const float fade = (std::clamp)((fadeSquared - distanceSquared) / (fadeSquared - 1.f), 0.f, 1.f);
    const float scale = noScaleOnFade ? baseScale : baseScale * fade;
    const float projectedRadius = modelRadius * scale;
    const float ssa = noScaleOnFade ? scale : projectedRadius * projectedRadius /
        (std::max)(distanceSquared, 1.f);
    if (!std::isfinite(scale) || !std::isfinite(ssa)) return {};
    if (ssa < ssaDiscard) return {scale, DetailGeometryCull::Lod};
    return {scale, DetailGeometryCull::None};
}

// Политика отбора detail-моделей для солнечных теней.
// По умолчанию minHeight = 0.0f и maxCascades = 4 для обратной совместимости;
// профиль кустов (BushDetailShadowCasterPolicy) отсекает мелкую траву (< 0.35 м)
// и ограничивает detail-тени первыми двумя ближними каскадами.
struct DetailShadowCasterPolicy
{
    float minHeight = 0.0f;
    uint32_t maxCascades = 4u;
};

inline constexpr DetailShadowCasterPolicy BushDetailShadowCasterPolicy() noexcept
{
    return {0.35f, 2u};
}

// Проверяет, может ли экземпляр с локальной высотой модели modelHeight и
// итоговым масштабом instanceScale отбрасывать тень согласно policy.
inline bool AllowDetailShadowCaster(float modelHeight, float instanceScale,
    const DetailShadowCasterPolicy& policy) noexcept
{
    if (!std::isfinite(modelHeight) || modelHeight < 0.f ||
        !std::isfinite(instanceScale) || instanceScale <= 0.f ||
        !std::isfinite(policy.minHeight) || policy.minHeight < 0.f)
        return false;
    if (policy.minHeight == 0.f)
        return true;
    const float worldHeight = modelHeight * instanceScale;
    return std::isfinite(worldHeight) && worldHeight >= policy.minHeight;
}

inline bool ReadDetailPolicyEnv(const char* name, std::string& out)
{
    out.clear();
#ifdef _WIN32
    char* buffer = nullptr;
    size_t length = 0;
    if (_dupenv_s(&buffer, &length, name) != 0 || !buffer)
        return false;
    out.assign(buffer);
    std::free(buffer);
    return !out.empty();
#else
    if (const char* value = std::getenv(name))
    {
        out.assign(value);
        return !out.empty();
    }
    return false;
#endif
}

// Считывает политику detail-теней из переменных окружения:
// OGSR_DX12_GAME_DETAIL_SHADOW_PROFILE ("bushes" | "all"),
// OGSR_DX12_GAME_DETAIL_SHADOW_MIN_HEIGHT (float >= 0),
// OGSR_DX12_GAME_DETAIL_SHADOW_MAX_CASCADES (0..4).
inline DetailShadowCasterPolicy ReadDetailShadowCasterPolicyFromEnv() noexcept
{
    DetailShadowCasterPolicy policy{};
    try
    {
        std::string value;
        if (ReadDetailPolicyEnv("OGSR_DX12_GAME_DETAIL_SHADOW_PROFILE", value))
        {
            if (value == "bushes" || value == "bush")
                policy = BushDetailShadowCasterPolicy();
            else if (value == "all" || value == "default")
                policy = DetailShadowCasterPolicy{};
        }
        if (ReadDetailPolicyEnv("OGSR_DX12_GAME_DETAIL_SHADOW_MIN_HEIGHT", value))
        {
            char* end = nullptr;
            const float parsed = std::strtof(value.c_str(), &end);
            if (end != value.c_str() && *end == '\0' &&
                std::isfinite(parsed) && parsed >= 0.f && parsed <= 100.f)
                policy.minHeight = parsed;
        }
        if (ReadDetailPolicyEnv("OGSR_DX12_GAME_DETAIL_SHADOW_MAX_CASCADES", value))
        {
            char* end = nullptr;
            const unsigned long parsed = std::strtoul(value.c_str(), &end, 10);
            if (end != value.c_str() && *end == '\0' && parsed <= 4ul)
                policy.maxCascades = static_cast<uint32_t>(parsed);
        }
    }
    catch (...)
    {
        return DetailShadowCasterPolicy{};
    }
    return policy;
}
}
