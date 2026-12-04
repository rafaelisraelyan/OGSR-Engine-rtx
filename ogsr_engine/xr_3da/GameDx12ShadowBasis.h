#pragma once

#include <DirectXMath.h>
#include <cmath>

namespace game_shadow12
{
// На входе единичное направление от источника к сцене.
inline DirectX::XMVECTOR AutomaticShadowUp(DirectX::FXMVECTOR direction) noexcept
{
    using namespace DirectX;
    return std::abs(XMVectorGetY(direction)) < 0.95f
        ? XMVectorSet(0, 1, 0, 0) : XMVectorSet(0, 0, 1, 0);
}

inline DirectX::XMVECTOR SunShadowUp(DirectX::FXMVECTOR direction) noexcept
{
    using namespace DirectX;
    const float directionY = XMVectorGetY(direction);
    if (directionY > 0.0f)
        return AutomaticShadowUp(direction);

    // Погодный миксер R4 задаёт солнце в нижней полусфере. Кратчайший
    // поворот от -Y переносит ось +Z непрерывно, в том числе через зенит.
    const auto down = XMVectorSet(0, -1, 0, 0);
    const auto anchorRight = XMVectorSet(0, 0, 1, 0);
    const auto right = XMVectorSubtract(anchorRight, XMVectorScale(XMVectorAdd(direction, down),
        XMVectorGetZ(direction) / (1.0f - directionY)));
    return XMVector3Cross(direction, right);
}

inline DirectX::XMVECTOR SpotShadowUp(DirectX::FXMVECTOR direction,
    DirectX::FXMVECTOR sourceRight) noexcept
{
    using namespace DirectX;
    // Как в light::optimize_smap_size: заданный right определяет ориентацию
    // проектора. LookTo ортогонализирует up и direction при построении вида.
    const auto up = XMVector3Cross(direction, sourceRight);
    const float lengthSquared = XMVectorGetX(XMVector3LengthSq(up));
    if (!std::isfinite(lengthSquared) || lengthSquared <= 1.0e-8f)
        return AutomaticShadowUp(direction);
    return up;
}
}
