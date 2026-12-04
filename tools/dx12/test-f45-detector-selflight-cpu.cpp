#include "stdafx.h"
#include "GameDx12RigidModel.h"
#include "bone.h"
#include "fmesh.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace
{
void Check(bool ok, const char* msg)
{
    if (!ok)
        throw std::runtime_error(msg);
}

void AppendBytes(std::vector<uint8_t>& dst, const void* src, size_t size)
{
    const auto* p = static_cast<const uint8_t*>(src);
    dst.insert(dst.end(), p, p + size);
}

void AppendChunk(std::vector<uint8_t>& dst, uint32_t id, std::span<const uint8_t> payload)
{
    const uint32_t size = static_cast<uint32_t>(payload.size());
    AppendBytes(dst, &id, sizeof(id));
    AppendBytes(dst, &size, sizeof(size));
    AppendBytes(dst, payload.data(), payload.size());
}

void AppendString(std::vector<uint8_t>& dst, std::string_view text)
{
    dst.insert(dst.end(), text.begin(), text.end());
    dst.push_back('\0');
}

std::vector<uint8_t> BuildSyntheticSkeletalOgf(std::string_view shader, std::string_view texture)
{
    // Child mesh (MT_SKELETON_GEOMDEF_ST)
    std::vector<uint8_t> childHeader;
    ogf_header ch{};
    ch.format_version = xrOGF_FormatVersion;
    ch.type = MT_SKELETON_GEOMDEF_ST;
    ch.shader_id = 0;
    ch.bb.min = {-0.1f, -0.1f, -0.1f};
    ch.bb.max = {0.1f, 0.1f, 0.1f};
    ch.bs.c = {0.0f, 0.0f, 0.0f};
    ch.bs.r = 0.2f;
    AppendBytes(childHeader, &ch, sizeof(ch));

    std::vector<uint8_t> texChunk;
    AppendString(texChunk, texture);
    AppendString(texChunk, shader);

    std::vector<uint8_t> vertsChunk;
    const uint32_t vfmt = OGF_VERTEXFORMAT_FVF_1L;
    const uint32_t vcount = 3;
    AppendBytes(vertsChunk, &vfmt, sizeof(vfmt));
    AppendBytes(vertsChunk, &vcount, sizeof(vcount));
    for (uint32_t i = 0; i < vcount; ++i)
    {
        vertBoned1W v{};
        v.P.set(static_cast<float>(i) * 0.01f, 0.0f, 0.0f);
        v.N.set(0.0f, 0.0f, 1.0f);
        v.u = 0.5f;
        v.v = 0.5f;
        v.matrix = 0;
        AppendBytes(vertsChunk, &v, sizeof(v));
    }

    std::vector<uint8_t> idxChunk;
    const uint32_t icount = 3;
    AppendBytes(idxChunk, &icount, sizeof(icount));
    const uint16_t indices[3]{0, 1, 2};
    AppendBytes(idxChunk, indices, sizeof(indices));

    std::vector<uint8_t> child;
    AppendChunk(child, OGF_HEADER, childHeader);
    AppendChunk(child, OGF_TEXTURE, texChunk);
    AppendChunk(child, OGF_VERTICES, vertsChunk);
    AppendChunk(child, OGF_INDICES, idxChunk);

    std::vector<uint8_t> children;
    AppendChunk(children, 0u, child);

    std::vector<uint8_t> bones;
    const uint32_t boneCount = 1;
    AppendBytes(bones, &boneCount, sizeof(boneCount));
    AppendString(bones, "bip01");
    AppendString(bones, "");
    Fobb box{};
    box.m_rotate.identity();
    box.m_translate.set(0.0f, 0.0f, 0.0f);
    box.m_halfsize.set(0.1f, 0.1f, 0.1f);
    AppendBytes(bones, &box, sizeof(box));

    std::vector<uint8_t> rootHeader;
    ogf_header rh = ch;
    rh.type = MT_SKELETON_ANIM;
    AppendBytes(rootHeader, &rh, sizeof(rh));

    std::vector<uint8_t> root;
    AppendChunk(root, OGF_HEADER, rootHeader);
    AppendChunk(root, OGF_S_BONE_NAMES, bones);
    AppendChunk(root, OGF_CHILDREN, children);
    return root;
}
} // namespace

int main()
{
    try
    {
        Check(gameaux12::CanonicalShaderName("Models\\SelfLight_Det") == "models_selflight_det",
            "CanonicalShaderName models_selflight_det");
        Check(gameaux12::ClassifySurface("Models\\SelfLight_Det") == gameaux12::SurfaceMode::Auto,
            "SurfaceMode before RigidModel ReadMaterial override");

        // 1. P1 target: models_selflight_det -> HudSelflightOnly (accepted without ogf_unsupported_material)
        {
            const auto ogf = BuildSyntheticSkeletalOgf("models\\selflight_det", "prop\\prop_lamp.dds,detail\\detail_0");
            gameaux12::SkeletalModelSource parsed;
            std::string reason;
            Check(gameaux12::ParseSkeletalModel(ogf, true, parsed, reason), reason.c_str());
            Check(parsed.parts.size() == 1, "selflight_det part count");
            const auto& part = parsed.parts[0];
            Check(part.materialRejection.empty(), "models_selflight_det must not produce materialRejection");
            Check(part.mesh.shader == "models\\selflight_det", "selflight_det shader string");
            Check(part.mesh.surface == gameaux12::SurfaceMode::HudSelflightOnly,
                "models_selflight_det must classify as SurfaceMode::HudSelflightOnly");
            Check(part.mesh.texture == "prop\\prop_lamp", "selflight_det texture extraction");
            Check(!gameaux12::DescribeSurfacePasses(part.mesh.surface).colorMaterialSupported,
                "HudSelflightOnly color pass excluded");
            Check(!gameaux12::CastsSunShadow(part.mesh.surface), "HudSelflightOnly casts no sun shadow");
        }

        // 2. Parity with models_selflightl -> HudSelflightOnly
        {
            const auto ogf = BuildSyntheticSkeletalOgf("models\\selflightl", "prop\\prop_lamp");
            gameaux12::SkeletalModelSource parsed;
            std::string reason;
            Check(gameaux12::ParseSkeletalModel(ogf, true, parsed, reason), reason.c_str());
            Check(parsed.parts[0].materialRejection.empty() &&
                parsed.parts[0].mesh.surface == gameaux12::SurfaceMode::HudSelflightOnly,
                "models_selflightl parity");
        }

        // 3. World emissive distinction: models_selflight -> WorldEmissiveOnly
        {
            const auto ogf = BuildSyntheticSkeletalOgf("models\\selflight", "prop\\prop_lamp");
            gameaux12::SkeletalModelSource parsed;
            std::string reason;
            Check(gameaux12::ParseSkeletalModel(ogf, true, parsed, reason), reason.c_str());
            Check(parsed.parts[0].materialRejection.empty() &&
                parsed.parts[0].mesh.surface == gameaux12::SurfaceMode::WorldEmissiveOnly,
                "models_selflight must stay WorldEmissiveOnly");
        }

        // 4. Negative control: unknown shader on skinned skeletal mesh must still reject as ogf_unsupported_material
        {
            const auto ogf = BuildSyntheticSkeletalOgf("models\\unknown_det_probe", "prop\\prop_lamp");
            gameaux12::SkeletalModelSource parsed;
            std::string reason;
            Check(gameaux12::ParseSkeletalModel(ogf, true, parsed, reason), reason.c_str());
            Check(parsed.parts[0].mesh.surface == gameaux12::SurfaceMode::Auto &&
                parsed.parts[0].materialRejection == "ogf_unsupported_material: models\\unknown_det_probe",
                "unknown skinned shader negative control failed");
        }

        std::puts("PASS GameDx12RigidModel CPU resolver: models_selflight_det & models_selflightl -> HudSelflightOnly; negative controls passed");
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
