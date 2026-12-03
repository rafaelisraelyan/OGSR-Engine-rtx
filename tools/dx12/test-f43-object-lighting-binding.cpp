#include "GameDx12ObjectLighting.h"

#include <cstdio>

using gamelight12::PackObjectLighting;

constexpr float faces[] = {0.125f, 0.25f, 0.5f, 0.75f, 1.0f, -0.0f};
constexpr float zeroFaces[6]{};
constexpr auto partial = PackObjectLighting(7, false, 0.25f, faces, 1);
constexpr auto unknown = PackObjectLighting(11, false, 0.0f, faces, 0);
constexpr auto validZero = PackObjectLighting(11, false, 0.0f, zeroFaces, 2);
constexpr auto scalarFallback = PackObjectLighting(4, false, 0.5f, nullptr, 2);
constexpr auto detail = PackObjectLighting(9, true, 0.25f, faces, 2);
constexpr auto hud = PackObjectLighting(12, false, 0.0f, faces, gamelight12::kR4HudHemi);

static_assert(partial.drawConstants == std::array<uint32_t, 8>{
    7u, 0x3e000000u, 0x3e800000u, 0x3f000000u, 0x3f400000u, 0x3f800000u, 0x80000000u, 1u});
static_assert(partial.usesObjectHemi && partial.scalarBits == 0x3e800000u);
static_assert(unknown.drawConstants == std::array<uint32_t, 8>{11u} && !unknown.usesObjectHemi);
static_assert(validZero.drawConstants == std::array<uint32_t, 8>{11u, 0u, 0u, 0u, 0u, 0u, 0u, 2u});
static_assert(validZero.usesObjectHemi && validZero.scalarBits == 0u);
static_assert(scalarFallback.drawConstants == std::array<uint32_t, 8>{4u});
static_assert(scalarFallback.usesObjectHemi && scalarFallback.scalarBits == 0x3f000000u);
static_assert(detail.drawConstants == std::array<uint32_t, 8>{9u});
static_assert(!detail.usesObjectHemi && detail.scalarBits == 0x3e800000u);
static_assert(hud.usesObjectHemi && hud.drawConstants == std::array<uint32_t, 8>{
    12u, 0x3e000000u, 0x3e800000u, 0x3f000000u, 0x3f400000u, 0x3f800000u, 0x80000000u, 3u});

int main()
{
    std::puts("PASS object lighting bindings: directional faces, validity, scalar fallback, detail path");
}
