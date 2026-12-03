#include "../../ogsr_engine/xr_3da/GameDx12BridgeCommandLine.h"
#include "../../ogsr_engine/xr_3da/GameDx12UiFrameMode.h"

#include <cstdio>

namespace
{
struct Case
{
    const char* name;
    const char* command;
    bool native;
    bool automatic;
};

constexpr Case cases[] = {
    {"owner_menu", R"("D:\Owner Kits\NATIVE-RTX\xrEngine.exe" -fsltx fsgame.ltx -nogameintro -log -ltx ogsr-owner-smoke-test.ltx -dx12_native_game)", true, false},
    {"r4_owner", R"("D:\Owner Kits\R4-CONTROL\xrEngine.exe" -fsltx fsgame.ltx -nogameintro -log -ltx ogsr-owner-smoke-test.ltx)", false, false},
    {"native_explicit_start", "xrEngine.exe -dx12_native_game -start server(jupiter_test/single/load) client(localhost)", true, true},
    {"bridge_conflict", "xrEngine.exe -dx12_native_game -dx12_game_bridge", false, false},
    {"bridge_with_start_conflict", "xrEngine.exe -dx12_native_game -dx12_game_bridge -start server(jupiter/single)", false, false},
    {"legacy_bridge", "xrEngine.exe -dx12_game_bridge", false, false},
    {"unsupported_autoload", "xrEngine.exe -dx12_native_game -load jupiter_test", false, false},
    {"missing_start_argument", "xrEngine.exe -dx12_native_game -start", false, false},
    {"malformed_start", "xrEngine.exe -dx12_native_game -start server()", false, false},
    {"malformed_target", "xrEngine.exe -dx12_native_game -start server(jupiter /single)", false, false},
    {"unterminated_start", "xrEngine.exe -dx12_native_game -start server(jupiter", false, false},
    {"flag_substring", "xrEngine.exe -dx12_native_game_preview", false, false},
    {"unterminated_quote", "xrEngine.exe -dx12_native_game \"", false, false},
};
}

int main()
{
#ifdef OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE
    constexpr bool bridgeEnabled = true;
#else
    constexpr bool bridgeEnabled = false;
#endif
    bool passed = true;
    for (const Case& input : cases)
    {
        const bool native = GameDx12Bridge_NativeRequested(input.command);
        const auto* startup = GameDx12Bridge_NativeStartupCommand(input.command);
        const bool automatic = startup && std::strncmp(startup, "start server(", 13) == 0;
        const bool ok = native == (bridgeEnabled && input.native) &&
            automatic == (bridgeEnabled && input.automatic) &&
            (startup != nullptr) == automatic;
        std::printf("%s native=%d automatic=%d %s\n", input.name, native, automatic, ok ? "PASS" : "FAIL");
        passed &= ok;
    }

    using namespace gameui12;
    const auto menu = SelectFrameRoute({true, false, false, false, true, false, false});
    const auto loading = SelectFrameRoute({true, true, false, false, false, false, false});
    const bool uiRoutes = menu.mode == FrameMode::StartupMenu && !menu.recordScene && !DrawLevelUi(menu.mode) &&
        loading.mode == FrameMode::Loading && !loading.recordScene && !DrawLevelUi(loading.mode);
    std::printf("no_level_routes %s\n", uiRoutes ? "PASS" : "FAIL");
    return passed && uiRoutes ? 0 : 1;
}
