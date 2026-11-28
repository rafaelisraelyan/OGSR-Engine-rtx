// Регрессионный тест совместимости vtable IKinematics между разными единицами трансляции
// (имитация xrGame без OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE и xrRender_R4 с ним).

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using BOOL = int;
constexpr int FALSE = 0;

struct Fvector { float x, y, z; };
struct Fvector3 { float x, y, z; };
struct Fmatrix { float m[4][4]; };
struct Fobb { float dummy[15]; };
struct Fbox { float min[3], max[3]; };
struct VisMask { u64 mask; };
struct shared_str { const char* p; };
template <typename T> struct xr_vector { T* p; };
#define ICF inline
#define IC inline

class CInifile;
class IBoneData { public: virtual ~IBoneData() = default; virtual u32 Tag() const = 0; };
class CBoneData;
class CBoneInstance;
class IKinematics;
class IKinematicsAnimated;
struct SEnumVerticesCallback;

#include "Include/xrRender/Kinematics.h"

#ifdef TEST_CALLER_TU

int CallFromXrGame(IKinematics* k)
{
    if (k->RChildCount() != 7u)
    {
        std::fprintf(stderr, "FAIL: RChildCount mismatch (%u)\n", k->RChildCount());
        return 1;
    }
    const u16 bones = k->LL_BoneCount();
    if (bones != 42u)
    {
        std::fprintf(stderr, "FAIL: LL_BoneCount hit wrong vtable slot (got=%u, expected=42)\n", bones);
        return 2;
    }
    const IBoneData& bd = k->GetBoneData(3u);
    if (bd.Tag() != 0xA55Au)
    {
        std::fprintf(stderr, "FAIL: GetBoneData hit wrong vtable slot (tag=0x%X)\n", bd.Tag());
        return 3;
    }
    return 0;
}

#else

class StubBoneData final : public IBoneData
{
public:
    u32 Tag() const override { return 0xA55Au; }
};

class StubKinematics final : public IKinematics
{
    StubBoneData m_bone;
    Fmatrix m_identity{};
    Fobb m_obb{};
    Fbox m_box{};
    VisMask m_vis{};
public:
    void SetRFlag(const u32, const bool) override {}
    bool GetRFlag(const u32) const override { return true; }
    u32 RChildCount() const override { return 7u; }
    u64 RigidVisibleChildMask() const override { return 0x15ull; }
    Fvector3 RC_VisBox(const u32) override { return {}; }
    Fvector3 RC_VisCenter(const u32) override { return {}; }
    Fvector3 RC_VisBorderMin(const u32) override { return {}; }
    Fvector3 RC_VisBorderMax(const u32) override { return {}; }
    void RC_Dump() override {}
    void Bone_Calculate(CBoneData*, Fmatrix*) override {}
    void Bone_GetAnimPos(Fmatrix&, u16, u8, bool) override {}
    bool PickBone(const Fmatrix&, pick_result&, float, const Fvector&, const Fvector&, u16) override { return false; }
    void EnumBoneVertices(SEnumVerticesCallback&, u16) override {}
    u16 LL_BoneID(const char*) const override { return 0; }
    u16 LL_BoneID(const shared_str&) const override { return 0; }
    const char* LL_BoneName(const u16) const override { return "stub"; }
    CInifile* LL_UserData() override { return nullptr; }
    ICF CBoneInstance& LL_GetBoneInstance(u16) override { std::abort(); }
    CBoneData& LL_GetData(u16) override { std::abort(); }
    const IBoneData& GetBoneData(u16 bone_id) const override
    {
        if (bone_id >= 42u)
        {
            std::fprintf(stderr, "FAIL: GetBoneData called with out-of-range bone_id=%u\n", bone_id);
            std::exit(4);
        }
        return m_bone;
    }
    u16 LL_BoneCount() const override { return 42u; }
    u16 LL_VisibleBoneCount() override { return 42u; }
    ICF Fmatrix& LL_GetTransform(u16) override { return m_identity; }
    ICF const Fmatrix& LL_GetTransform(u16) const override { return m_identity; }
    ICF Fmatrix& LL_GetTransform_R(u16) override { return m_identity; }
    Fobb& LL_GetBox(u16) override { return m_obb; }
    const Fbox& GetBox() const override { return m_box; }
    void LL_GetBindTransform(xr_vector<Fmatrix>&) override {}
    int LL_GetBoneGroups(xr_vector<xr_vector<u16>>&) override { return 0; }
    u16 LL_GetBoneRoot() override { return 0; }
    void LL_SetBoneRoot(u16) override {}
    BOOL LL_GetBoneVisible(u16) override { return 1; }
    void LL_SetBoneVisible(u16, BOOL, BOOL) override {}
    VisMask LL_GetBonesVisible() override { return m_vis; }
    void LL_SetBonesVisible(VisMask) override {}
    void CalculateBones(BOOL) override {}
    void CalculateBones_Invalidate() override {}
    void Callback(UpdateCallback, void*) override {}
    void SetUpdateCallback(UpdateCallback) override {}
    void SetUpdateCallbackParam(void*) override {}
    UpdateCallback GetUpdateCallback() override { return nullptr; }
    void* GetUpdateCallbackParam() override { return nullptr; }
    IRenderVisual* dcast_RenderVisual() override { return nullptr; }
    IKinematicsAnimated* dcast_PKinematicsAnimated() override { return nullptr; }
#ifdef DEBUG
    void DebugRender(Fmatrix&) override {}
#endif
    shared_str getDebugName() override { return {"stub"}; }
};

int CallFromXrGame(IKinematics* k);

int main()
{
    StubKinematics sk;
    const int rc = CallFromXrGame(&sk);
    if (rc != 0)
        return rc;
    if (sk.RigidVisibleChildMask() != 0x15ull)
    {
        std::fprintf(stderr, "FAIL: RigidVisibleChildMask mismatch\n");
        return 5;
    }
    std::printf("PASS: test-f43-r3-kinematics-abi (cross-TU IKinematics vtable parity)\n");
    return 0;
}
#endif
