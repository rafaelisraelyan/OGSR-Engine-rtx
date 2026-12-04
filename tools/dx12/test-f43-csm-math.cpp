#include "GameDx12SunCascades.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <stdexcept>

using namespace DirectX;
using namespace game_shadow12;

void Require(bool result, const char* message)
{
    if (!result)
        throw std::runtime_error(message);
}

XMFLOAT4X4 Camera(const XMFLOAT3& eye, float fov, float nearPlane, float farPlane, float yaw = 0)
{
    XMFLOAT4X4 matrix;
    XMStoreFloat4x4(&matrix, XMMatrixLookToLH(XMLoadFloat3(&eye),
        XMVectorSet(std::sin(yaw), 0, std::cos(yaw), 0), XMVectorSet(0, 1, 0, 0)) *
        XMMatrixPerspectiveFovLH(fov, 16.0f / 9.0f, nearPlane, farPlane));
    return matrix;
}

bool Covers(const SunCascade& cascade, FXMVECTOR position)
{
    XMFLOAT3 clip;
    XMStoreFloat3(&clip, XMVector3TransformCoord(position, XMLoadFloat4x4(&cascade.viewProjection)));
    return std::abs(clip.x) < 1 && std::abs(clip.y) < 1 && clip.z >= 0 && clip.z <= 1;
}

void CheckSingleMapComparison()
{
    // Мелкая плоская грань. FR3 теряет её нормаль при абсолютном пороге.
    constexpr float pixelWorld = 0.0005f;
    constexpr float slope = 0.125f;
    const auto dx = XMVectorSet(pixelWorld, 0, pixelWorld * slope, 0);
    const auto dy = XMVectorSet(0, pixelWorld, 0, 0);
    Require(XMVectorGetX(XMVector3LengthSq(XMVector3Cross(dx, dy))) < 1.0e-12f, "FR3 threshold reproduced");
    const auto normal = XMVector3Normalize(XMVector3Cross(
        XMVectorScale(dx, 1.0f / pixelWorld), XMVectorScale(dy, 1.0f / pixelWorld)));
    const float gradient = -XMVectorGetX(normal) / XMVectorGetZ(normal);
    Require(std::abs(gradient - slope) < 1e-6f, "scale independent receiver normal");
    uint32_t legacyVisible = 0, correctedVisible = 0, occluderVisible = 0;
    for (const float offset : {-0.5f / 2048, 0.5f / 2048})
    {
        const float stored = 0.4f + offset * slope;
        const float comparison = 0.4f - 0.000015f;
        legacyVisible += comparison <= stored;
        correctedVisible += comparison + offset * gradient <= stored;
        occluderVisible += comparison + offset * gradient <= stored - 0.001f;
    }
    Require(legacyVisible == 1 && correctedVisible == 2 && occluderVisible == 0, "receiver vs occluder comparison");
    std::puts("PASS original FR3 threshold and corrected sloped-plane comparison");
}

int main()
{
    try
    {
        CheckSingleMapComparison();
        const XMFLOAT3 eye{20, 3, 50};
        const float origin[]{eye.x, eye.y, eye.z};
        const XMFLOAT3 sunlight{0.45f, -0.80f, 0.35f};
        const auto light = XMVector3Normalize(XMLoadFloat3(&sunlight));
        constexpr float fov = 1.25f;
        const auto camera = Camera(eye, fov, 0.3f, 500.0f);
        for (uint32_t count = 1; count <= MaxSunCascades; ++count)
        {
            for (const uint32_t resolution : {1024u, 2048u, 4096u})
            {
                SunPlan plan, continuousPlan;
                Require(MakeSunPlan(camera, origin, sunlight, count, resolution, 160, plan), "build cascade projections");
                Require(MakeSunPlan(camera, origin, sunlight, count, resolution, 160, continuousPlan, true), "build continuous cascade projections");
                Require(plan.count == count && std::abs(plan.cascades[0].splitNear - 0.3f) < 0.001f, "camera near/depth");
                Require(std::abs(plan.cascades[count - 1].splitFar - 160.0f) < 0.001f, "camera far cap");
                float previousBlend = plan.cascades[0].splitNear;
                float previousFar = previousBlend;
                for (uint32_t slice = 0; slice < count; ++slice)
                {
                    const auto& cascade = plan.cascades[slice];
                    Require(cascade.splitNear == previousFar && cascade.splitNear < cascade.blendStart &&
                        cascade.blendStart < cascade.splitFar, "ordered splits and overlap");
                    Require(std::abs(cascade.texelWorld * resolution - 2.0f * cascade.radius) < 0.001f, "world texel size");
                    for (const float depth : {previousBlend, cascade.splitFar})
                    {
                        const float halfHeight = std::tan(fov / 2) * depth;
                        for (const float x : {-1.0f, 1.0f})
                        {
                            for (const float y : {-1.0f, 1.0f})
                            {
                                const auto point = XMVectorSet(eye.x + x * halfHeight * (16.0f / 9.0f),
                                    eye.y + y * halfHeight, eye.z + depth, 1);
                                Require(Covers(cascade, point), "receiver corner coverage");
                                const auto projected = XMVector3TransformCoord(point, XMLoadFloat4x4(&continuousPlan.cascades[slice].viewProjection));
                                const float margin = 8.0f / resolution;
                                Require(std::abs(XMVectorGetX(projected)) <= 1.0f - margin + 1e-5f &&
                                    std::abs(XMVectorGetY(projected)) <= 1.0f - margin + 1e-5f, "continuous filter guard");
                                Require(Covers(cascade, XMVectorSubtract(point, XMVectorScale(light, 120))), "off-camera caster coverage");
                            }
                        }
                    }
                    previousBlend = cascade.blendStart;
                    previousFar = cascade.splitFar;
                }
            }
        }
        const float center[]{0, 0, 0};
        const XMFLOAT3 direction{0, 0, 1};
        SunPlan original, shifted, rotated, limited;
        auto centerCamera = Camera({0, 0, 0}, fov, 0.1f, 500);
        Require(MakeSunPlan(centerCamera, center, direction, 3, 2048, 160, original), "centered plan");
        const float moved[]{0.1f * original.cascades[0].texelWorld, 0, 0};
        Require(MakeSunPlan(Camera({moved[0], 0, 0}, fov, 0.1f, 500), moved, direction, 3, 2048, 160, shifted), "shifted plan");
        Require(MakeSunPlan(Camera({0, 0, 0}, fov, 0.1f, 500, 0.8f), center, direction, 3, 2048, 160, rotated), "rotated plan");
        for (uint32_t i = 0; i < 3; ++i)
        {
            Require(original.cascades[i].lightCenter.x == shifted.cascades[i].lightCenter.x, "subtexel XY stabilization");
            Require(std::abs(original.cascades[i].radius - rotated.cascades[i].radius) <= 1.0e-4f * original.cascades[i].radius,
                "rotation-stable radius");
        }
        // Тест 360-градусной инвариантности при вращении камеры на больших координатах Jupiter.
        {
            const XMFLOAT3 jupiterEye{420.5f, 12.3f, -315.7f};
            const float jupiterOrigin[]{jupiterEye.x, jupiterEye.y, jupiterEye.z};
            SunPlan jupiterBase;
            Require(MakeSunPlan(Camera(jupiterEye, fov, 0.2f, 800.0f, 0.0f), jupiterOrigin, sunlight, 4, 2048, 160.0f, jupiterBase, true),
                "jupiter base plan");
            float maxRadiusDelta = 0.0f;
            float maxTexelDelta = 0.0f;
            for (int deg = 1; deg < 360; ++deg)
            {
                const float yaw = static_cast<float>(deg) * (3.14159265358979323846f / 180.0f);
                SunPlan jupiterRot;
                Require(MakeSunPlan(Camera(jupiterEye, fov, 0.2f, 800.0f, yaw), jupiterOrigin, sunlight, 4, 2048, 160.0f, jupiterRot, true),
                    "jupiter rotated plan");
                for (uint32_t i = 0; i < 4; ++i)
                {
                    maxRadiusDelta = (std::max)(maxRadiusDelta,
                        std::abs(jupiterRot.cascades[i].radius - jupiterBase.cascades[i].radius));
                    maxTexelDelta = (std::max)(maxTexelDelta,
                        std::abs(jupiterRot.cascades[i].texelWorld - jupiterBase.cascades[i].texelWorld));
                    Require(std::abs(jupiterRot.cascades[i].radius - jupiterBase.cascades[i].radius) <=
                        1.0e-4f * jupiterBase.cascades[i].radius, "jupiter 360 radius invariance");
                    Require(std::abs(jupiterRot.cascades[i].texelWorld - jupiterBase.cascades[i].texelWorld) <=
                        1.0e-4f * jupiterBase.cascades[i].texelWorld, "jupiter 360 texelWorld invariance");
                }
            }
            // Проверка кратности lightCenter шагу texelWorld при сдвиге на больших координатах.
            const float shiftedOrigin[]{
                jupiterEye.x + 0.15f * jupiterBase.cascades[0].texelWorld,
                jupiterEye.y - 0.1f * jupiterBase.cascades[0].texelWorld,
                jupiterEye.z + 0.2f * jupiterBase.cascades[0].texelWorld};
            SunPlan jupiterShifted;
            Require(MakeSunPlan(Camera({shiftedOrigin[0], shiftedOrigin[1], shiftedOrigin[2]}, fov, 0.2f, 800.0f, 0.35f),
                shiftedOrigin, sunlight, 4, 2048, 160.0f, jupiterShifted, true), "jupiter shifted plan");
            for (uint32_t i = 0; i < 4; ++i)
            {
                const auto& c = jupiterShifted.cascades[i];
                const float tw = c.texelWorld;
                for (const float v : {c.lightCenter.x, c.lightCenter.y, c.lightCenter.z})
                {
                    const float snapped = std::round(v / tw) * tw;
                    Require(std::abs(v - snapped) <= 1.0e-5f * (1.0f + std::abs(v)), "lightCenter multiple of texelWorld");
                }
            }
            std::printf("PASS Jupiter 360 rotation invariance (maxRadiusDelta=%.6g, maxTexelDelta=%.6g)\n",
                maxRadiusDelta, maxTexelDelta);
        }
        Require(MakeSunPlan(Camera({0, 0, 0}, 2.85f, 0.7f, 42.0f), center, {0.01f, -1, 0}, 4, 2048, 160, limited),
            "wide FOV/vertical sun");
        Require(std::abs(limited.cascades[3].splitFar - 42.0f) < 0.005f, "physical far plane");
        // При вертикальном солнце дальний горизонтальный отрезок лежит
        // целиком в плоскости карты. Диагональ квадрата обязана его вместить.
        SunPlan vertical;
        const XMFLOAT3 overhead{0, -1, 0};
        Require(MakeSunPlan(camera, origin, overhead, 3, 2048, 160, vertical, true), "vertical sun fit");
        constexpr float ixWidth[] = {15.0f, 40.0f, 160.0f};
        for (uint32_t i = 0; i < vertical.count; ++i)
        {
            const auto& c = vertical.cascades[i];
            const float minWidth = 2.0f * std::tan(fov / 2) * c.splitFar * (16.0f / 9.0f) / std::sqrt(2.0f);
            Require(minWidth > ixWidth[i], "IX-Ray fixed width comparison");
            const float near = i == 0 ? c.splitNear : vertical.cascades[i - 1].blendStart;
            for (const float depth : {near, c.splitFar})
            {
                const float halfHeight = std::tan(fov / 2) * depth;
                for (const float x : {-1.0f, 1.0f})
                    for (const float y : {-1.0f, 1.0f})
                    {
                        const auto receiver = XMVectorSet(eye.x + x * halfHeight * (16.0f / 9.0f),
                            eye.y + y * halfHeight, eye.z + depth, 1.0f);
                        const auto blocker = XMVectorAdd(receiver, XMVectorSet(0, 160.0f, 0, 0));
                        Require(Covers(c, receiver) && Covers(c, blocker), "vertical receiver and blocker coverage");
                    }
            }
            std::printf("density cascade=%u ix_width=%.2f required_min_width=%.2f ogsr_width=%.2f texel_m=%.5f\n",
                i, ixWidth[i], minWidth, c.radius * 2.0f, c.texelWorld);
        }
        // Камера и frustum те же, меняется только направление солнца.
        const auto nearPole = [](float y) { return XMFLOAT3{std::sqrt(1.0f - y*y), -y, 0.0f}; };
        const auto nearPoleBefore = nearPole(.9499f);
        const auto nearPoleAfter = nearPole(.9501f);
        SunPlan poleBefore, poleAfter;
        Require(MakeSunPlan(camera, origin, nearPoleBefore, 3, 2048, 160, poleBefore, true) &&
            MakeSunPlan(camera, origin, nearPoleAfter, 3, 2048, 160, poleAfter, true), "sun-only threshold fixture");
        const auto right = [](const SunPlan& plan)
        {
            const auto& m = plan.cascades[0].viewProjection;
            return XMVector3Normalize(XMVectorSet(m._11, m._21, m._31, 0));
        };
        const auto beforeDir = XMLoadFloat3(&nearPoleBefore);
        const auto afterDir = XMLoadFloat3(&nearPoleAfter);
        const auto legacyRight = [](FXMVECTOR direction)
        {
            return XMVector3Normalize(XMVector3Cross(AutomaticShadowUp(direction), direction));
        };
        const float legacyDot = XMVectorGetX(XMVector3Dot(legacyRight(beforeDir), legacyRight(afterDir)));
        const float basisDot = XMVectorGetX(XMVector3Dot(right(poleBefore), right(poleAfter)));
        Require(std::abs(legacyDot) < 0.01f && basisDot > 0.99999f &&
            poleBefore.cascades[0].texelWorld == poleAfter.cascades[0].texelWorld,
            "sun-only basis continuity across the old cutoff");
        SunPlan repeated;
        Require(MakeSunPlan(camera, origin, nearPoleBefore, 3, 2048, 160, repeated, true),
            "fixed camera and sun repeated");
        for (uint32_t index = 0; index < repeated.count; ++index)
            Require(std::memcmp(&poleBefore.cascades[index].viewProjection, &repeated.cascades[index].viewProjection,
                sizeof(XMFLOAT4X4)) == 0, "fixed camera and sun matrices must be bit-stable");
        const auto zenith = XMVectorSet(0, -1, 0, 0);
        Require(XMVectorGetX(XMVector3Dot(SunShadowUp(zenith), SunShadowUp(afterDir))) > 0.9f,
            "sun basis is finite through zenith");

        const auto spotRight = [](FXMVECTOR direction, FXMVECTOR sourceRight)
        {
            const auto up = SpotShadowUp(direction, sourceRight);
            return XMVector3Normalize(XMVector3Cross(up, direction));
        };
        const auto sourceRight = XMVectorSet(0, 0, -1, 0);
        const float spotDot = XMVectorGetX(XMVector3Dot(spotRight(beforeDir, sourceRight), spotRight(afterDir, sourceRight)));
        Require(spotDot > 0.99999f, "authored spot basis continuity across the old cutoff");
        const auto facing = XMVectorSet(0, 0, 1, 0);
        const auto rolled = XMVectorSet(0, 1, 0, 0);
        Require(XMVectorGetX(XMVector3Dot(spotRight(facing, rolled), rolled)) > 0.99999f,
            "authored spot roll reached the projection");
        Require(XMVectorGetX(XMVector3Dot(spotRight(beforeDir, beforeDir), legacyRight(beforeDir))) > 0.99999f,
            "collinear spot axis retains a valid fallback");
        std::printf("shadow basis y=.9499/.9501 legacy_right_dot=%.8f corrected_sun_dot=%.8f source_spot_dot=%.8f\n",
            legacyDot, basisDot, spotDot);
        const float nan = std::numeric_limits<float>::quiet_NaN();
        Require(!MakeSunPlan(camera, origin, {nan, 0, 0}, 3, 2048, 160, limited) && limited.count == 0, "invalid sun");
        Require(!MakeSunPlan(camera, origin, {}, 3, 2048, 160, limited), "zero sun direction");
        Require(!MakeSunPlan(camera, origin, sunlight, 5, 2048, 160, limited), "capacity guard");
        Require(!MakeSunPlan(camera, origin, sunlight, 3, 1536, 160, limited), "resolution guard");
        Require(!MakeSunPlan({}, origin, sunlight, 3, 2048, 160, limited), "singular camera");
        uint32_t mask = 0;
        for (uint32_t id = 0; id < MaxViews; ++id)
        {
            const View view{id};
            mask |= 1u << id;
            Require(view.IsSun() ? view.Slice() < MaxSunCascades : view.Slice() < LocalLayers, "projection identity");
        }
        Require(mask == ((1u << MaxViews) - 1u), "distinct projection bits for all shadow views");
        std::puts("PASS 1/2/3/4 projections, 1024/2048/4096, camera bounds, overlap, caster reach, snapping and validation");
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::fprintf(stderr, "FAIL: %s\n", exception.what());
        return 1;
    }
}
