param(
    [Parameter(Mandatory)][string]$OutputRoot,
    [string]$VcVarsPath = 'C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/VC/Auxiliary/Build/vcvars64.bat',
    [ValidateSet('warp','RTX')][string[]]$Adapters = @('warp','RTX'),
    [switch]$KernelOnly,
    [switch]$Production,
    [switch]$BuildOnly,
    [switch]$DiagnosticShadowTable
)
$ErrorActionPreference = 'Stop'
if ($DiagnosticShadowTable -and (-not $Production -or -not $BuildOnly)) {
    throw 'DiagnosticShadowTable requires Production and BuildOnly'
}
$source = (Resolve-Path (Join-Path $PSScriptRoot '../..')).ProviderPath
$engine = Join-Path $source 'ogsr_engine/xr_3da'
$render = Join-Path $source 'ogsr_engine/Layers/xrRenderDX12'
$output = New-Item -ItemType Directory -Path $OutputRoot
$env:OGSR_TEST_TOOLS = $PSScriptRoot
$env:OGSR_TEST_ENGINE = $engine
$env:OGSR_TEST_RENDER = $render
$env:OGSR_TEST_GR = Join-Path $source 'ogsr_engine/Layers/JobSystem/include'
$env:OGSR_TEST_MATH = Join-Path $source '3rd_party/Src/DirectXMath/DirectXMath/Inc'
$env:OGSR_TEST_VCVARS = (Resolve-Path -LiteralPath $VcVarsPath).ProviderPath
$env:OGSR_TEST_CONTACT_PRODUCTION = if ($Production) { '/DOGSR_TEST_HUD_CONTACT_PRODUCTION' } else { '' }
$env:OGSR_TEST_CONTACT_EXTRA = if ($Production) { '"' + (Join-Path $engine 'GameDx12ParticleRenderer.cpp') + '"' } else { '' }
$env:TEMP = $env:TMP = $output.FullName
$record = [ordered]@{
    run = $output.FullName
    start = [DateTimeOffset]::Now.ToString('o')
    worktree = $source
    head = (git -C $source rev-parse HEAD)
    target = 'Standalone NativeFrame, production shader sources. No game'
    kernelOnly = [bool]$KernelOnly
    productionPso = [bool]$Production
    buildOnly = [bool]$BuildOnly
    diagnosticShadowTable = [bool]$DiagnosticShadowTable
    toolchain = 'MSVC 14.44, SDK 10.0.26100.0, x64'
    inputs = @(
        (Get-FileHash (Join-Path $PSScriptRoot 'test-f45-hud-contact.cpp')),
        (Get-FileHash (Join-Path $engine 'GameDx12StaticScene.cpp')),
        (Get-FileHash (Join-Path $engine 'GameDx12NativeFrame.cpp')),
        (Get-FileHash (Join-Path $engine 'GameDx12FrameComposition.cpp')),
        (Get-FileHash (Join-Path $engine 'GameDx12HudContact.h')),
        (Get-FileHash (Join-Path $engine 'GameDx12HudLightingHlsl.h')),
        (Get-FileHash (Join-Path $engine 'GameDx12HudMaterial.h')),
        (Get-FileHash (Join-Path $engine 'GameDx12ShadowFilterHlsl.h'))
    )
    adapters = [ordered]@{}
    result = 'RUNNING'
}
Push-Location $output.FullName
try {
    $record | ConvertTo-Json -Depth 4 | Set-Content run.json
    if ($Production) {
        & (Join-Path $PSScriptRoot 'test-f43-production-pso.ps1') -OutputDirectory (Join-Path $output.FullName 'pso') -ExtractOnly
        $extractedPath = Join-Path $output.FullName 'pso/production-pso.inc'
        if ($DiagnosticShadowTable) {
            $text = Get-Content -LiteralPath $extractedPath -Raw
            $original = 'm_shadowPageSampling = game_shadow12::ShadowDescriptors::Supported(*device);'
            if ([regex]::Matches($text, [regex]::Escape($original)).Count -ne 1) {
                throw 'Expected exactly one shadow-table selection in extracted PSO'
            }
            $gate = 'm_shadowPageSampling = game_shadow12::ShadowDescriptors::Supported(*device) && !std::getenv("OGSR_TEST_SHADOW_SRV_SINGLE");'
            $originalPath = Join-Path $output.FullName 'pso/production-pso.original.inc'
            [IO.File]::Copy($extractedPath, $originalPath)
            $record.inputs += Get-FileHash $originalPath
            $text.Replace($original, $gate) | Set-Content -LiteralPath $extractedPath -Encoding utf8 -NoNewline
        }
        $record.inputs += Get-FileHash $extractedPath
    }
    $shaderSource = Get-Content -Raw (Join-Path $engine 'GameDx12StaticScene.cpp')
    @('#include "GameDx12HudSelflight.h"', '#include "GameDx12WorldEmissive.h"', '#include "GameDx12HudLightingHlsl.h"') + @(foreach($pattern in @('(?s)struct LocalLightGpu\s*\{.*?\};',
            '(?s)struct SceneFrameConstants\s*\{.*?\};',
            '(?s)constexpr const char\* kFrameShaderConstants = .*?\n\)";',
            '(?s)constexpr const char\* kAuxVertexShader = .*?\n\)";',
            '(?s)const std::string kScenePixelShader = .*?\n\)";'))
        {
            $fragment = [regex]::Match($shaderSource, $pattern)
            if (!$fragment.Success) { throw "Missing production source fragment $pattern" }
            $fragment.Value
        }) | Set-Content -Encoding utf8 contact-scene-source.inc
    $nativeSource = Get-Content -Raw (Join-Path $engine 'GameDx12NativeFrame.cpp')
    $nativeSource.Replace('#include "stdafx.h"', ('#include <Windows.h>' + [char]10 + 'void Msg(const char*, ...);')) |
        Set-Content -Encoding utf8 native-frame.cpp
    @'
@echo off
call "%OGSR_TEST_VCVARS%" 10.0.26100.0 -vcvars_ver=14.44
if errorlevel 1 exit /b 1
cl /Bv /nologo /EHsc /std:c++20 /O2 /utf-8 /DNOMINMAX /DOGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE %OGSR_TEST_CONTACT_PRODUCTION% /D_CRT_SECURE_NO_WARNINGS /I. /I"%OGSR_TEST_ENGINE%" /I"%OGSR_TEST_RENDER%" /I"%OGSR_TEST_GR%" /I"%OGSR_TEST_MATH%" "%OGSR_TEST_TOOLS%\test-f45-hud-contact.cpp" native-frame.cpp "%OGSR_TEST_ENGINE%\GameDx12FrameComposition.cpp" %OGSR_TEST_CONTACT_EXTRA% /Fe:contact.exe /link d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib user32.lib
exit /b %errorlevel%
'@ | Set-Content -Encoding ascii compile.cmd
    $prevErrorAction = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        & ./compile.cmd *> compile.log
        if ($LASTEXITCODE) { throw 'Compile failed. See compile.log' }
        & ./contact.exe cpu *> cpu.log
        if ($LASTEXITCODE) { throw 'CPU oracle failed' }
        if ($BuildOnly) {
            & ./contact.exe shader-compile *> shader-compile.log
            if ($LASTEXITCODE) { throw 'CPU shader compile failed' }
            $record.result = 'PASS_BUILD_ONLY'
            return
        }
        foreach($adapter in $Adapters) {
            foreach($mode in 'normal','world-depth') {
                $path = New-Item -ItemType Directory -Path ($adapter+'-'+$mode)
                Push-Location $path.FullName
                try {
                    $fixtureArgs = @($adapter, $mode)
                    if ($KernelOnly) { $fixtureArgs += 'kernel' }
                    & ../contact.exe @fixtureArgs *> result.log
                    $exit = $LASTEXITCODE
                    $pass = if ($mode -eq 'normal') { $exit -eq 0 }
                        else { $exit -eq 1 -and (Select-String 'case=sun-hit.*actual=160 expected=72' result.log -Quiet) }
                    $record.adapters["$adapter-$mode"] = @{exit = $exit; pass = $pass}
                } finally { Pop-Location }
            }
        }
    } finally { $ErrorActionPreference = $prevErrorAction }
    if ($record.adapters.Values.Where({!$_.pass}).Count) { throw 'GPU controls failed. See run.json and per-mode logs' }
    $record.result = 'PASS'
} finally {
    if ($record.result -eq 'RUNNING') { $record.result = 'FAIL' }
    $record.end = [DateTimeOffset]::Now.ToString('o')
    $record | ConvertTo-Json -Depth 4 | Set-Content run.json
    Pop-Location
}
