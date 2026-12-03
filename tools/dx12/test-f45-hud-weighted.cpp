#include "stdafx.h"
#include "GameDx12RigidModel.h"
#include "SkeletonMotionDefs.h"
#include "bone.h"
#include "fmesh.h"

#include <array>
#include <bit>
#include <cstdio>
#include <fstream>
#include <stdexcept>

namespace gameaux12
{
struct GameVisuals
{
#include "hud-pose-declarations.inc"
    Frame m_frame;
    std::vector<Fmatrix> m_rawBones;
    std::vector<std::span<const BoneLocalBounds>> m_meshBoneBoundSpans;
};
#include "hud-pose-production.inc"
}

namespace
{
using Bytes = std::span<const uint8_t>;
using DirectX::XMFLOAT4X4;

void Check(bool condition, const char* reason)
{
    if (!condition)
        throw std::runtime_error(reason);
}

class Reader
{
public:
    explicit Reader(Bytes bytes) : bytes(bytes) {}

    Bytes Take(size_t size)
    {
        Check(size <= bytes.size(), "asset chunk bounds");
        const auto result = bytes.first(size);
        bytes = bytes.subspan(size);
        return result;
    }

    template <class T> T Read()
    {
        T result;
        std::memcpy(&result, Take(sizeof(result)).data(), sizeof(result));
        return result;
    }

    std::string String()
    {
        const auto* end = static_cast<const uint8_t*>(std::memchr(bytes.data(), 0, bytes.size()));
        Check(end != nullptr, "asset string bounds");
        const auto data = Take(static_cast<size_t>(end - bytes.data()) + 1);
        return {reinterpret_cast<const char*>(data.data()), data.size() - 1};
    }

    bool Empty() const { return bytes.empty(); }

private:
    Bytes bytes;
};

Bytes Chunk(Bytes bytes, uint32_t requested)
{
    Reader chunks(bytes);
    while (!chunks.Empty())
    {
        const uint32_t id = chunks.Read<uint32_t>();
        const auto value = chunks.Take(chunks.Read<uint32_t>());
        if (id == requested)
            return value;
    }
    throw std::runtime_error("asset required chunk");
}

struct Bone
{
    std::string name;
    std::string parent;
    Fmatrix inverseBind;
};

struct Motion
{
    std::vector<Bone> bones;
    std::array<std::vector<Fmatrix>, 2> locators;
    std::array<std::vector<Fmatrix>, 2> skin;
};

size_t BoneIndex(const std::vector<Bone>& bones, std::string_view name)
{
    for (size_t i = 0; i < bones.size(); ++i)
        if (bones[i].name == name)
            return i;
    throw std::runtime_error("asset missing bone");
}

Fmatrix AbsoluteBone(const std::vector<Bone>& bones, std::span<const Fmatrix> local, size_t index, size_t depth = 0)
{
    Check(depth < bones.size(), "asset recursive bone");
    if (bones[index].parent.empty())
        return local[index];
    Fmatrix result;
    result.mul_43(AbsoluteBone(bones, local, BoneIndex(bones, bones[index].parent), depth + 1), local[index]);
    return result;
}

Motion ReadMotion(Bytes ogf, Bytes motionSource, std::string_view name, std::array<uint32_t, 2> frames)
{
    Reader names(Chunk(ogf, OGF_S_BONE_NAMES));
    Motion result;
    result.bones.resize(names.Read<uint32_t>());
    Check(!result.bones.empty() && result.bones.size() <= gameaux12::kMaxBones, "asset bone count");
    for (auto& bone : result.bones)
    {
        bone.name = names.String();
        bone.parent = names.String();
        names.Take(sizeof(Fobb));
    }
    Check(names.Empty(), "asset bone names trailing bytes");

    Reader ik(Chunk(ogf, OGF_S_IKDATA));
    std::vector<Fmatrix> bind(result.bones.size());
    for (Fmatrix& matrix : bind)
    {
        const uint32_t version = ik.Read<uint32_t>();
        Check(version <= 1, "asset unknown IK data version");
        ik.String();
        ik.Take(sizeof(SBoneShape));
        // SJointIKData::Import, затем CKinematics::Load. Структуры в файле упакованы.
        ik.Take(72 + 4 * version);
        const auto angles = ik.Read<Fvector>();
        const auto position = ik.Read<Fvector>();
        ik.Take(sizeof(float) + sizeof(Fvector));
        matrix.setXYZi(angles).translate_over(position);
    }
    Check(ik.Empty(), "asset bind trailing bytes");
    for (size_t bone = 0; bone < result.bones.size(); ++bone)
        result.bones[bone].inverseBind.invert(AbsoluteBone(result.bones, bind, bone));

    Reader params(Chunk(motionSource, OGF_S_SMPARAMS));
    Check(params.Read<uint16_t>() <= xrOGF_SMParamsVersion, "asset motion parameters version");
    const uint16_t partitions = params.Read<uint16_t>();
    std::vector<size_t> remap(result.bones.size(), SIZE_MAX);
    for (uint16_t p = 0; p < partitions; ++p)
    {
        params.String();
        const uint16_t count = params.Read<uint16_t>();
        for (uint16_t i = 0; i < count; ++i)
        {
            const std::string name = params.String();
            const auto packed = params.Read<uint32_t>();
            Check(packed < remap.size() && remap[packed] == SIZE_MAX, "asset motion remap");
            remap[packed] = BoneIndex(result.bones, name);
        }
    }

    const Bytes motions = Chunk(motionSource, OGF_S_MOTIONS);
    const auto count = Reader(Chunk(motions, 0)).Read<uint32_t>();
    Bytes selected;
    for (uint32_t i = 1; i <= count && selected.empty(); ++i)
    {
        const auto chunk = Chunk(motions, i);
        if (Reader(chunk).String() == name)
            selected = chunk;
    }
    Check(!selected.empty(), "asset requested motion");
    Reader motion(selected);
    motion.String();
    const auto frameCount = motion.Read<uint32_t>();
    Check(frames[0] < frameCount && frames[1] < frameCount, "asset motion frame range");
    std::array<std::vector<Fmatrix>, 2> local;
    for (auto& frame : local)
        frame.resize(remap.size());

    for (const auto bone : remap)
    {
        Check(bone < remap.size(), "asset incomplete motion remap");
        const uint8_t flags = motion.Read<uint8_t>();
        Check((flags & ~7u) == 0, "asset unknown motion flags");
        const bool fixedRotation = (flags & 2) != 0;
        if (!fixedRotation)
            motion.Take(sizeof(uint32_t));
        const auto rotations = motion.Take(8 * (fixedRotation ? 1 : frameCount));
        Bytes translations;
        Fvector scale{};
        const bool translation16 = (flags & 4) != 0;
        const size_t translationStride = translation16 ? 6 : 3;
        if (flags & 1)
        {
            motion.Take(sizeof(uint32_t));
            translations = motion.Take(translationStride * frameCount);
            scale = motion.Read<Fvector>();
        }
        const auto offset = motion.Read<Fvector>();
        for (size_t i = 0; i < frames.size(); ++i)
        {
            Reader rotation(rotations.subspan(fixedRotation ? 0 : frames[i] * 8, 8));
            Fquaternion quaternion;
            quaternion.x = rotation.Read<int16_t>() * KEY_QuantI;
            quaternion.y = rotation.Read<int16_t>() * KEY_QuantI;
            quaternion.z = rotation.Read<int16_t>() * KEY_QuantI;
            quaternion.w = rotation.Read<int16_t>() * KEY_QuantI;
            Fvector translation = offset;
            if (!translations.empty())
            {
                Reader encoded(translations.subspan(frames[i] * translationStride, translationStride));
                const auto component = [&] { return translation16 ? int{encoded.Read<int16_t>()} : int{encoded.Read<int8_t>()}; };
                translation.x += component() * scale.x;
                translation.y += component() * scale.y;
                translation.z += component() * scale.z;
            }
            local[i][bone].mk_xform(quaternion, translation);
        }
    }
    Check(motion.Empty(), "asset motion trailing bytes");
    for (size_t i = 0; i < frames.size(); ++i)
    {
        auto& skin = result.skin[i];
        auto& locators = result.locators[i];
        skin.resize(remap.size());
        locators.resize(remap.size());
        for (size_t bone = 0; bone < remap.size(); ++bone)
        {
            locators[bone] = AbsoluteBone(result.bones, local[i], bone);
            skin[bone].mul_43(locators[bone], result.bones[bone].inverseBind);
        }
    }
    return result;
}

Fvector ApplyPacked(const XMFLOAT4X4& matrix, const Fvector& point)
{
    const DirectX::XMFLOAT3 input(point.x, point.y, point.z);
    DirectX::XMFLOAT3 output;
    DirectX::XMStoreFloat3(&output, DirectX::XMVector3Transform(DirectX::XMLoadFloat3(&input), DirectX::XMLoadFloat4x4(&matrix)));
    return {output.x, output.y, output.z};
}

Fvector SkinR4(const vertBoned2W& vertex, std::span<const Fmatrix> bones)
{
    Fvector p0, p1, result;
    bones[vertex.matrix0].transform_tiny(p0, vertex.P);
    bones[vertex.matrix1].transform_tiny(p1, vertex.P);
    result.lerp(p0, p1, vertex.w);
    return result;
}

std::array<float, 4> ProjectNative(const XMFLOAT4X4& matrix, const Fvector& point)
{
    DirectX::XMFLOAT4 value;
    DirectX::XMStoreFloat4(&value, DirectX::XMVector4Transform(
        DirectX::XMVectorSet(point.x, point.y, point.z, 1.f), DirectX::XMLoadFloat4x4(&matrix)));
    return {value.x, value.y, value.z, value.w};
}

float Difference(const Fvector& a, const Fvector& b)
{
    return (std::max)({std::abs(a.x - b.x), std::abs(a.y - b.y), std::abs(a.z - b.z)});
}

struct DetectorBones
{
    const Motion& motion;
    size_t frame;
    bool wrongBind;
    uint16_t LL_BoneID(const char* name) const { return static_cast<uint16_t>(BoneIndex(motion.bones, name)); }
    const Fmatrix& LL_GetTransform(uint16_t bone) const
    {
        return wrongBind ? motion.skin[frame][bone] : motion.locators[frame][bone];
    }
};
struct DetectorItem
{
    Fmatrix m_item_transform;
    const DetectorBones* m_model;
    const DetectorItem* HudItemData() const { return this; }
};
struct CUIArtefactDetectorElite
{
    const DetectorItem* m_parent;
    Fmatrix m_map_attach_offset;
    void GetUILocatorMatrix(Fmatrix&);
};
#include "detector-locator-production.inc"

Fvector DetectorConfigVector(Bytes config, std::string_view field)
{
    std::string_view text(reinterpret_cast<const char*>(config.data()), config.size());
    const size_t section = text.find("[detector_elite]:");
    Check(section != text.npos, "asset detector config section");
    text.remove_prefix(section);
    const size_t sectionEnd = text.find("\n[");
    Check(sectionEnd != text.npos, "asset detector config section range");
    text = text.substr(0, sectionEnd);
    const size_t index = text.find(field);
    Check(index != text.npos, "asset detector config field");
    text.remove_prefix(index);
    const size_t assignment = text.find('=');
    const size_t end = text.find('\n', field.size());
    Check(assignment < end && end != text.npos, "asset detector config vector range");
    const std::string value(text.substr(assignment + 1, end - assignment - 1));
    Fvector vector;
    Check(std::sscanf(value.c_str(), "%f ,%f ,%f", &vector.x, &vector.y, &vector.z) == 3,
          "asset detector config vector");
    return vector;
}

void ValidateDetector(Bytes ogf, Bytes omf, Bytes config, std::wstring_view mode)
{
    gameaux12::SkeletalModelSource parsed;
    std::string reason;
    const bool success = gameaux12::ParseSkeletalModel(ogf, true, parsed, reason);
    Check(success, reason.c_str());
    Check(parsed.boneCount == 5 && parsed.parts.size() == 2, "detector part membership");
    Check(parsed.parts[0].mesh.shader == "models\\selflightl" && parsed.parts[0].materialRejection.empty() &&
          parsed.parts[0].mesh.surface == gameaux12::SurfaceMode::HudSelflightOnly &&
          !gameaux12::DescribeSurfacePasses(parsed.parts[0].mesh.surface).colorMaterialSupported &&
          !gameaux12::CastsSunShadow(parsed.parts[0].mesh.surface),
          "detector emissive screen material boundary changed");
    const auto motion = ReadMotion(ogf, omf, "dev_detector_3_draw", {10, 30});
    const size_t cover = BoneIndex(motion.bones, "cover");
    const auto translation = DetectorConfigVector(config, "\nui_p");
    auto rotation = DetectorConfigVector(config, "\nui_r");
    rotation.mul(PI / 180.f);
    Fmatrix attachOffset;
    attachOffset.setHPB(rotation.x, rotation.y, rotation.z).translate_over(translation);
    Fmatrix item;
    item.setXYZi(0.08f, -0.12f, 0.13f).translate_over(-0.15f, 0.05f, 0.7f);
    Fmatrix projection;
    projection.build_projection(deg2rad(67.f), .6725f, HUD_VIEWPORT_NEAR, 325.f);
    XMFLOAT4X4 itemProjection;
    std::memcpy(&itemProjection, &projection, sizeof(Fmatrix));
    const Fvector vertex{.006f, -.011f, 0.f}; // Точка на плоскости LIT для проверки координат.
    Fvector previous{};
    for (size_t frame = 0; frame < motion.locators.size(); ++frame)
    {
        const DetectorBones bones{motion, frame, mode == L"use-skin-locator"};
        const DetectorItem hud{item, &bones};
        CUIArtefactDetectorElite ui{&hud, attachOffset};
        Fmatrix captured;
        ui.GetUILocatorMatrix(captured);
        Fvector actual, offset, coverPoint, expected;
        captured.transform_tiny(actual, vertex);
        attachOffset.transform_tiny(offset, vertex);
        motion.locators[frame][cover].transform_tiny(coverPoint, offset);
        item.transform_tiny(expected, coverPoint);
        Check(Difference(actual, expected) < .000002f, "detector raw cover locator");

        XMFLOAT4X4 local, wvp;
        std::memcpy(&local, &captured, sizeof(Fmatrix));
        DirectX::XMStoreFloat4x4(&wvp, DirectX::XMMatrixMultiply(
            DirectX::XMLoadFloat4x4(&local), DirectX::XMLoadFloat4x4(&itemProjection)));
        const auto clip = ProjectNative(wvp, vertex);
        const auto oracle = ProjectNative(itemProjection, expected);
        for (size_t axis = 0; axis < clip.size(); ++axis)
            Check(std::abs(clip[axis] - oracle[axis]) < .000002f, "detector relative item clip");
        if (frame > 0)
            Check(Difference(actual, previous) > .0001f, "detector non-degenerate animated locator");
        std::printf("detector sample=%zu cover=%zu clip=%.7f,%.7f,%.7f,%.7f screen=models/selflightl(hud_only)\n",
             frame, cover, clip[0], clip[1], clip[2], clip[3]);
        previous = actual;
    }
}

void Validate(Bytes ogf, std::wstring_view mode)
{
    gameaux12::SkeletalModelSource parsed;
    std::string reason;
    const bool success = gameaux12::ParseSkeletalModel(ogf, true, parsed, reason);
    Check(success, reason.c_str());
    Check(parsed.boneCount == 51 && parsed.parts.size() == 3, "production part membership");
    const auto& hands = parsed.parts[2].mesh;
    Check(parsed.parts[2].materialRejection.empty() && hands.shader == "models\\model", "production hands material");
    Check(!parsed.parts[0].materialRejection.empty() && !parsed.parts[1].materialRejection.empty(),
          "weapon child material boundary changed");

    const auto reload = ReadMotion(ogf, ogf, "reload", {18, 45});
    Reader vertices(Chunk(Chunk(Chunk(ogf, OGF_CHILDREN), 2), OGF_VERTICES));
    Check(vertices.Read<uint32_t>() == OGF_VERTEXFORMAT_FVF_2L, "asset hands weight format");
    Check(vertices.Read<uint32_t>() == hands.vertices.size(), "production hands vertex membership");

    const Fvector cameraPosition{7.5f, -4.0f, 3.0f};
    Fvector cameraDirection;
    cameraDirection.set(0.12f, -0.07f, 1.0f).normalize();
    Fvector right;
    right.crossproduct(Fvector{0.f, 1.f, 0.f}, cameraDirection).normalize();
    Fvector up;
    up.crossproduct(cameraDirection, right);
    Fvector offset;
    offset.mul(cameraDirection, 0.72f);
    Fmatrix itemPlacement;
    itemPlacement.setXYZi(0.04f, -0.18f, 0.12f).translate_over(offset);
    Fmatrix worldPlacement = itemPlacement;
    if (mode != L"missing-camera-placement")
        worldPlacement.c.add(cameraPosition);

    constexpr float aspect = 0.6725f; // Смоделированное сглаженное Device.fASPECT, высота/ширина.
    constexpr float fovDegrees = 67.f;
    constexpr float farZ = 325.f;
    const float cot = 1.f / std::tan(deg2rad(fovDegrees) * 0.5f);
    Fmatrix projection, itemView, worldView, itemProjection, worldProjection, oldProjection;
    projection.build_projection(deg2rad(fovDegrees), mode == L"reciprocal-aspect" ? 1.f / aspect : aspect,
                                HUD_VIEWPORT_NEAR, farZ);
    itemView.build_camera_dir(Fvector{}, cameraDirection, up);
    worldView.build_camera_dir(cameraPosition, cameraDirection, up);
    itemProjection.mul(projection, itemView);
    worldProjection.mul(projection, worldView);
    Fmatrix oldView;
    oldView.build_camera_dir(Fvector{7.48f, -4.02f, 2.98f}, cameraDirection, up);
    oldProjection.mul(projection, oldView);
    gameaux12::Frame frame;
    const auto& previous = mode == L"replace-previous" ? worldProjection : oldProjection;
    std::memcpy(&frame.previousHudViewProjection, &previous, sizeof(Fmatrix));
    std::memcpy(&frame.hudViewProjection, &worldProjection, sizeof(Fmatrix));
    std::memcpy(&frame.itemViewProjection, &itemProjection, sizeof(Fmatrix));
    Check(std::memcmp(&frame.previousHudViewProjection, &frame.hudViewProjection, sizeof(Fmatrix)) != 0,
          "HUD previous projection");

    gameaux12::GameVisuals visuals;
    visuals.m_frame.objectMeshes.push_back(0);
    visuals.m_meshBoneBoundSpans.push_back(hands.boneBounds);
    gameaux12::GameVisuals::CaptureItem item{};
    item.world = worldPlacement;
    item.boneCount = parsed.boneCount;
    item.meshCount = 1;
    std::array<std::vector<XMFLOAT4X4>, 2> packed;
    std::array<gameaux12::GameVisuals::PoseResult, 2> bounds;
    for (size_t step = 0; step < packed.size(); ++step)
    {
        packed[step].resize(parsed.boneCount);
        visuals.m_rawBones = reload.skin[step];
        bounds[step] = visuals.ResolvePose(item, packed[step]);
        Check(bounds[step].valid && bounds[step].animated, "production animated bounds");
    }

    size_t weighted = 0;
    float maxMotion = 0.f, maxError = 0.f, maxProjectionError = 0.f;
    for (const auto& native : hands.vertices)
    {
        const auto raw = vertices.Read<vertBoned2W>();
        if (raw.matrix0 == raw.matrix1 || raw.w < 0.1f || raw.w > 0.9f)
            continue;
        ++weighted;
        Check(native.bones[0] == raw.matrix0 && native.bones[1] == raw.matrix1 &&
              native.weights[0] == 1.f - raw.w && native.weights[1] == raw.w, "production two-bone vertex unpack");
        const Fvector local = {native.position[0], native.position[1], native.position[2]};
        const auto expectedPose0 = SkinR4(raw, reload.skin[0]);
        const auto expectedPose1 = SkinR4(raw, reload.skin[1]);
        maxMotion = (std::max)(maxMotion, Difference(expectedPose0, expectedPose1));
        for (size_t step = 0; step < packed.size(); ++step)
        {
            Fvector actual, expected, relative;
            const auto a = ApplyPacked(packed[step][native.bones[0]], local);
            const uint32_t bone1 = mode == L"reuse-first-bone" ? native.bones[0] : native.bones[1];
            const auto b = ApplyPacked(packed[step][bone1], local);
            actual.mul(a, native.weights[0]).mad(b, native.weights[1]);
            itemPlacement.transform_tiny(relative, step == 0 ? expectedPose0 : expectedPose1);
            expected.add(relative, cameraPosition);
            const float poseError = Difference(actual, expected);
            Check(poseError < 0.00002f, "production weighted HUD position");
            maxError = (std::max)(maxError, poseError);

            const auto& bound = bounds[step];
            Fvector fromCenter;
            fromCenter.sub(actual, Fvector{bound.center[0], bound.center[1], bound.center[2]});
            Check(fromCenter.magnitude() <= bound.radius, "weighted vertex escaped animated bounds");

            const auto clip = ProjectNative(frame.hudViewProjection, actual);
            const auto locatorClip = ProjectNative(frame.itemViewProjection, relative);
            const float z = relative.dotproduct(cameraDirection);
            const float linearScale = farZ / (farZ - HUD_VIEWPORT_NEAR);
            const std::array<float, 4> oracle = {relative.dotproduct(right) * cot * aspect,
                relative.dotproduct(up) * cot, (z - HUD_VIEWPORT_NEAR) * linearScale, z};
            for (size_t axis = 0; axis < oracle.size(); ++axis)
            {
                const float error = std::abs(clip[axis] - oracle[axis]);
                Check(error < 0.00002f && std::abs(locatorClip[axis] - oracle[axis]) < 0.00002f,
                      "HUD independent clip oracle");
                maxProjectionError = (std::max)(maxProjectionError, error);
            }
        }
    }
    Check(vertices.Empty() && weighted >= 50 && maxMotion > 0.01f, "non-degenerate weighted animation coverage");
    std::printf("PASS bones=%u hands_vertices=%zu weighted_vertices=%zu reload_frames=18,45 "
                "unsupported_weapon_parts=2 max_motion=%.8f max_weighted_error=%.8f max_clip_error=%.8f\n",
                parsed.boneCount, hands.vertices.size(), weighted, maxMotion, maxError, maxProjectionError);
}

std::vector<uint8_t> ReadRange(const wchar_t* path, uint64_t offset, size_t size)
{
    std::ifstream archive(path, std::ios::binary);
    archive.seekg(static_cast<std::streamoff>(offset));
    std::vector<uint8_t> buffer(size);
    archive.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
    Check(!!archive, "asset archive range");
    return buffer;
}
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        Check(argc == 7, "arguments: archive offset bytes mode detector-archive detector-configs");
        const auto offset = std::stoull(argv[2]);
        const auto bytes = std::stoull(argv[3]);
        Check(bytes == 478267, "asset PM length");
        Validate(ReadRange(argv[1], offset, static_cast<size_t>(bytes)), argv[4]);
        ValidateDetector(ReadRange(argv[5], 167638472, 83681), ReadRange(argv[5], 167722153, 3883),
                         ReadRange(argv[6], 3616979, 13331), argv[4]);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::printf("FAIL %s\n", error.what());
        return 1;
    }
}
