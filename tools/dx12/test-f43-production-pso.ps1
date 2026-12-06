[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutputDirectory,
    [switch]$Warp,
    [string]$Adapter = 'RTX 5070 Laptop',
    [string[]]$Cases = @('legacy/legacy','subtexel3/legacy','legacy/subtexel3',
        'subtexel5/legacy','legacy/subtexel5','subtexel5/subtexel5','subtexel7/subtexel7'),
    [string]$SceneRef,
    [switch]$ReproduceConstantLocal,
    [switch]$WorldOrder,
    [switch]$WorldOrderLegacyBindings,
    [switch]$ExtractOnly,
    [switch]$BuildOnly
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$out = New-Item -ItemType Directory -Path $OutputDirectory
$engine = Join-Path $root 'ogsr_engine/xr_3da'
$math = Join-Path $root '3rd_party/Src/DirectXMath/DirectXMath/Inc'
$vc = 'C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/VC/Tools/MSVC/14.44.35207'
$kit = 'C:/Program Files (x86)/Windows Kits/10'
$sdk = '10.0.26100.0'
$env:INCLUDE = "$vc/include;$kit/Include/$sdk/ucrt;$kit/Include/$sdk/shared;$kit/Include/$sdk/um;$kit/Include/$sdk/winrt"
$env:LIB = "$vc/lib/x64;$kit/Lib/$sdk/ucrt/x64;$kit/Lib/$sdk/um/x64"
if ($SceneRef) {
    $scene = (git -C $root show "${SceneRef}:ogsr_engine/xr_3da/GameDx12StaticScene.cpp") -join "`n"
    if ($LASTEXITCODE) { throw 'git show failed' }
    $header = (git -C $root show "${SceneRef}:ogsr_engine/xr_3da/GameDx12StaticScene.h") -join "`n"
    if ($LASTEXITCODE) { throw 'git show header failed' }
    [IO.File]::WriteAllText((Join-Path $out.FullName 'GameDx12StaticScene.h'), $header)
} else {
    $scene = [System.IO.File]::ReadAllText("$engine/GameDx12StaticScene.cpp", [System.Text.Encoding]::UTF8)
}
$hasSunBiasPso = $scene.Contains('m_sunBiasPipelines')
if ($WorldOrderLegacyBindings) {
    if (!$WorldOrder) { throw 'WorldOrderLegacyBindings requires WorldOrder' }
    # Изолируем встроенную legacy ветку PSO при расследовании сбоя WARP.
    $selection = 'm_shadowPageSampling = game_shadow12::ShadowDescriptors::Supported(*device);'
    if (!$scene.Contains($selection)) { throw 'Не найден выбор legacy bindings' }
    $scene = $scene.Replace($selection, 'm_shadowPageSampling = false;')
}
if ($ReproduceConstantLocal) {
    $from = 'return ContinuousLocalFilter(coords, gradient, address, (int)clamp(LocalFilterRadius, 1u, 3u));'
    $to = 'return ContinuousLocalFilter(coords, gradient, address, OGSR_DX12_CONTINUOUS_LOCAL);'
    if (!$scene.Contains($from)) { throw 'Не найден аргумент радиуса для отрицательной проверки' }
    $scene = $scene.Replace($from, $to)
}
# Компилируются полные объявления и тела production-функций из выбранного среза.
# Отдельная программа не линкует загрузчик уровня и игровую логику.
function Read-Production([string]$Pattern) {
    $match = [regex]::Match($scene, $Pattern)
    if (!$match.Success) { throw "Не найден production-блок $Pattern" }
    $match.Value
}
$declarations = @(
    Read-Production '(?s)constexpr uint32_t kLocalShadowLayers = .*?static_assert\(kFrameConstantsSize == \d+\);'
    foreach ($name in @('ShadowLayerRoot','LocalShadowSrvRoot','WaterSrvCount','HemiSrvRoot','TerrainSrvRoot',
        'TerrainScaleRoot','LocalLightBufferRoot','LocalProjectionBufferRoot','LocalPageShapesRoot',
        'ClusterGridRoot','ClusterIndicesRoot','TerrainTextureCount')) {
        Read-Production "(?:constexpr uint32_t k$name = [^;]+|using gamescene12::k$name);"
    }
    if ($hasSunBiasPso) {
        Read-Production '(?s)bool SceneSunShadowsRequested\(\).*?(?=bool SceneLitDecalsEnabled)'
    }
    Read-Production '(?s)bool SceneDynamicSunShadowsRequested\(\).*?(?=// Experimental policies)'
    if ($hasSunBiasPso) {
        Read-Production '(?s)uint32_t SceneSunFilter\(\).*?(?=uint32_t SceneLocalShadowBanksRequested)'
    } else {
        Read-Production '(?s)uint32_t SceneSunFilter\(\).*?(?=struct SunSettings)'
    }
    Read-Production 'using Clock = [^;]+;'
    Read-Production '(?s)constexpr const char\* kFrameShaderConstants = R"\(.*?(?=// Шесть плоскостей)'
    Read-Production '(?s)void PrewarmStockDetector\(.*?\r?\n\}(?=\r?\n\}\r?\n\r?\nbool GameDx12StaticScene12::CreatePipeline)'
)
$definitions = @(
    Read-Production '(?s)bool GameDx12StaticScene12::Fail\(.*?(?=void GameDx12StaticScene12::BuildShadowCasterTrees)'
    Read-Production '(?s)bool GameDx12StaticScene12::CreatePipeline\(.*?(?=bool GameDx12StaticScene12::CreateFrameConstants)'
)
$sourceHeaders = @('#include <chrono>', '#include "GameDx12WaterHlsl.h"', '#include "GameDx12WaterRecording.h"',
    '#include "GameDx12SceneDetailBindings.h"')
if ($scene.Contains('gamehud12::kContactShadowsHlsl')) { $sourceHeaders += '#include "GameDx12HudContact.h"' }
if ($scene.Contains('gamehud12::kMaterialLightingHlsl')) { $sourceHeaders += '#include "GameDx12HudLightingHlsl.h"' }
if ($scene.Contains('gamehud12::SelflightPipelineCache')) { $sourceHeaders += '#include "GameDx12HudSelflight.h"' }
if ($scene.Contains('gameworldemissive12::')) { $sourceHeaders += '#include "GameDx12WorldEmissive.h"' }
($sourceHeaders + @('namespace {') +
    $declarations + @('}') + $definitions) |
    Set-Content -LiteralPath "$($out.FullName)/production-pso.inc" -Encoding utf8
if ($ExtractOnly) { return }
$cl = "$vc/bin/HostX64/x64/cl.exe"
$probeDefines = @()
if ($hasSunBiasPso) { $probeDefines += '/DOGSR_TEST_SUN_BIAS_PSO' }
$extraSources = @()
$savedWaterEnv = $env:OGSR_DX12_GAME_WATER
$env:OGSR_DX12_GAME_WATER = '1'
if ($WorldOrder) {
    if ($SceneRef) { throw 'WorldOrder requires the matching live source tree' }
    $probeDefines += '/DOGSR_TEST_WORLD_ORDER'
    $Cases = @('world/order')
    $env:OGSR_DX12_PSO_TEST_GBV = '1'
    $native = [IO.File]::ReadAllText("$engine/GameDx12NativeFrame.cpp")
    $shim = "#include <Windows.h>`nvoid Msg(const char*, ...);"
    $native = $native.Replace('#include "stdafx.h"', $shim)
    $nativePath = Join-Path $out.FullName 'production-native-frame.cpp'
    [IO.File]::WriteAllText($nativePath, $native)
    $extraSources = @($nativePath, "$engine/GameDx12FrameComposition.cpp", "$engine/GameDx12ParticleRenderer.cpp")
}
Push-Location $out.FullName
$prevErrorAction = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
try {
    & $cl /nologo /std:c++20 /EHsc /utf-8 /MT /O2 /DNOMINMAX /DOGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE `
        @probeDefines "/I$($out.FullName)" "/I$engine" "/I$math" "/I$root/ogsr_engine/Layers/xrRenderDX12" `
        "/I$root/ogsr_engine/Layers/JobSystem/include" `
        "$PSScriptRoot/test-f43-production-pso.cpp" @extraSources `
        /Fe:production-pso.exe /link d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib user32.lib 2>&1 |
        Tee-Object -FilePath build.log
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    if ($BuildOnly) { return }
    $failed = $false
    foreach ($case in $Cases) {
        $sun, $local = $case.Split('/')
        if (!$sun -or !$local) { throw "Неверный сценарий $case" }
        $device = if ($Warp) { 'warp' } else { $Adapter }
        $log = "$sun-$local.log"
        & ./production-pso.exe $device $sun $local 2>&1 | Tee-Object -FilePath $log
        if ($LASTEXITCODE) { $failed = $true }
    }
    if ($failed) { exit 1 }
} finally {
    $env:OGSR_DX12_GAME_WATER = $savedWaterEnv
    $ErrorActionPreference = $prevErrorAction
    Pop-Location
}
