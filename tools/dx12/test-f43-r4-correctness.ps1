[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutputDirectory,
    [Parameter(Mandatory)][string]$JobLibrary
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$out = New-Item -ItemType Directory -Path $OutputDirectory
$jobs = (Resolve-Path -LiteralPath $JobLibrary).Path
$engine = Join-Path $root 'ogsr_engine/xr_3da'
$gr = Join-Path $root 'ogsr_engine/Layers/JobSystem'
$math = Join-Path $root '3rd_party/Src/DirectXMath/DirectXMath/Inc'
$vc = 'C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/VC/Tools/MSVC/14.44.35207'
$kit = 'C:/Program Files (x86)/Windows Kits/10'
$sdk = '10.0.26100.0'
$env:INCLUDE = "$vc/include;$kit/Include/$sdk/ucrt;$kit/Include/$sdk/shared;$kit/Include/$sdk/um"
$env:LIB = "$vc/lib/x64;$kit/Lib/$sdk/ucrt/x64;$kit/Lib/$sdk/um/x64"
$cl = "$vc/bin/HostX64/x64/cl.exe"
$lf = [string][char]10

function Read-Source([string]$Path) {
    [IO.File]::ReadAllText((Join-Path $engine $Path)).Replace([string][char]13, '')
}
function Slice([string]$Source, [string]$From, [string]$To) {
    $first = $Source.IndexOf($From, [StringComparison]::Ordinal)
    if ($first -lt 0) { throw "Начало блока не найдено: $From" }
    $last = $Source.IndexOf($To, $first + $From.Length, [StringComparison]::Ordinal)
    if ($last -lt 0) { throw "Конец блока не найдено: $To" }
    $Source.Substring($first, $last - $first)
}

$scene = Read-Source 'GameDx12StaticScene.cpp'
$sceneHeader = Read-Source 'GameDx12StaticScene.h'
$visuals = Read-Source 'GameDx12GameVisuals.cpp'
$grSource = Read-Source 'GameDx12J2APreparation.cpp'
$grHeader = Read-Source 'GameDx12J2APreparation.h'
$telemetry = Read-Source 'EngineFrameTelemetry.cpp'
$capture = Slice $scene 'GameDx12StaticScene12::SunFrame GameDx12StaticScene12::CaptureSunFrame' 'bool GameDx12StaticScene12::RecordNativeFrame'
$constants = [regex]::Matches($scene, 'constexpr float kSunShadow(?:Radius|Forward) = [^;]+;').Value
if ($constants.Count -ne 2) { throw 'Не найдены константы legacy fallback' }

# Методы движка компилируются с моделями игровых объектов и GPU-регистрации.
$files = [ordered]@{
    'sun-frame.inc' = Slice $sceneHeader '    struct SunFrame' '    bool RecordNativeFrame('
    'sun-source.inc' = @(
        'namespace {'
        $constants
        (Slice $scene 'DirectX::XMFLOAT4X4 SunShadowViewProjection(' 'uint32_t RequiredAuxBones')
        (Slice $scene 'using FrustumPlane = game_shadow12::ShadowCullPlane;' 'bool SphereInside(')
        '}'
        $capture
    ) -join $lf
    'gr-source.inc' = @(
        (Slice $grHeader 'struct GameDx12GRRangeStats12' '// Общий GR pool')
        (Slice $grSource 'bool GameDx12GR_RunRanges(' 'void GameDx12J2A_Shutdown()')
    ) -join $lf
    'visuals-header.inc' = (Read-Source 'GameDx12GameVisuals.h').Replace('#pragma once', '').Replace('#include "GameDx12StaticScene.h"', '')
    'visuals-source.inc' = (Slice $visuals 'namespace gameaux12' 'void GameVisuals::LogPresent(') + $lf + '}' + $lf
    'GameDx12LevelDetails.h' = (Read-Source 'GameDx12LevelDetails.h').Replace('#include "../xrCDB/xrXRC.h"', 'struct xrXRC {};')
    'GameDx12DetailShadowDraws.h' = Read-Source 'GameDx12DetailShadowDraws.h'
    'GameDx12DetailGeometryPolicy.h' = Read-Source 'GameDx12DetailGeometryPolicy.h'
    'GameDx12PresentationPolicy.h' = Read-Source 'GameDx12PresentationPolicy.h'
    'EngineFrameTelemetry.cpp' = $telemetry.Replace('#include "stdafx.h"', '#include <Windows.h>'+$lf+'void Msg(const char*, ...);')
    'EngineFrameTelemetry.h' = Read-Source 'EngineFrameTelemetry.h'
}

function Build-Fixture([string]$Name, [string]$File, [string]$Before, [string]$After) {
    $directory = New-Item -ItemType Directory -Path (Join-Path $out.FullName $Name)
    foreach ($entry in $files.GetEnumerator()) {
        $value = $entry.Value
        if ($entry.Key -eq $File) {
            if (!$value.Contains($Before)) { throw "Мутация $Name не совпала с кодом" }
            $value = $value.Replace($Before, $After)
        }
        [IO.File]::WriteAllText((Join-Path $directory.FullName $entry.Key), $value)
    }
    Push-Location -LiteralPath $directory.FullName
    try {
        $options = @('/nologo','/EHsc','/std:c++20','/utf-8','/MT','/O2','/DNOMINMAX','/D_CRT_SECURE_NO_WARNINGS',
            "/I$($directory.FullName)","/I$engine","/I$math","/I$gr/include","/I$root/ogsr_engine/Layers/xrRender",
            "$PSScriptRoot/test-f43-r4-correctness.cpp",'EngineFrameTelemetry.cpp','/Fe:correctness.exe','/link',$jobs)
        & $cl @options *> build.log
        if ($LASTEXITCODE -ne 0) {
            Get-Content -LiteralPath build.log -Tail 35 | Out-Host
            throw "MSVC: $Name, код $LASTEXITCODE"
        }
    } finally { Pop-Location }
    $directory.FullName
}

function Invoke-Fixture([string]$Directory, [string]$Case, [string]$Name, [string]$ExpectedFailure) {
    $env:OGSR_DX12_GAME_DETAILS = if ($Case -eq 'details' -and $Name -ne 'details-disabled') { '1' } else { '0' }
    $env:OGSR_DX12_GAME_RIGID = if ($Case -ne 'details' -or $Name -in 'details-rigid','details-both') { '1' } else { '0' }
    $env:OGSR_DX12_GAME_SKINNED = if ($Case -ne 'details' -or $Name -in 'details-skinned','details-both') { '1' } else { '0' }
    $env:OGSR_DX12_GAME_GR = if ($Case -eq 'poses') { $Name } else { 'serial' }
    $env:OGSR_DX12_GAME_LIGHTING = '0'
    $env:OGSR_DX12_GAME_HEMI = '0'
    $env:OGSR_FRAME_TELEMETRY = '1'
    $env:OGSR_FRAME_LOG_SPIKES = '0'
    $env:OGSR_BENCHMARK_EXIT_FRAMES = '600'
    $env:OGSR_FRAME_TELEMETRY_MAX_SAMPLES = '800'
    $env:OGSR_FRAME_TELEMETRY_CSV = if ($Case -eq 'telemetry') { Join-Path $Directory "$Name.csv" } else { '' }
    $log = Join-Path $Directory "$Name.log"
    & (Join-Path $Directory 'correctness.exe') $Case *> $log
    $code = $LASTEXITCODE
    $actual = Get-Content -LiteralPath $log -Raw
    if ($ExpectedFailure) {
        if ($code -ne 1 -or !$actual.Contains("FAIL $ExpectedFailure")) { throw "Мутация $Case/$Name не обнаружена: $actual" }
    } elseif ($code -ne 0 -or !$actual.Contains('PASS ')) {
        throw "Тест $Case/${Name}: $actual"
    }
    "$Case $Name exit=$code $($actual.Trim())"
}

$suite = Join-Path $out.FullName 'suite.log'
$base = Build-Fixture 'production' '' '' ''
foreach ($case in @('sun', 'details', 'models', 'bounds', 'telemetry', 'pacing')) {
    Invoke-Fixture $base $case $case '' | Tee-Object -FilePath $suite -Append
}
foreach ($mode in @('details-rigid', 'details-skinned', 'details-both', 'details-disabled')) {
    Invoke-Fixture $base 'details' $mode '' | Tee-Object -FilePath $suite -Append
}
$parity = foreach ($mode in @('serial', 'parallel', 'verify')) {
    $result = Invoke-Fixture $base 'poses' $mode ''
    $result | Out-Host
    $result | Add-Content -LiteralPath $suite -Encoding utf8
    ([regex]::Match($result, 'poses_hash=([0-9a-f]+)')).Groups[1].Value
}
if (($parity | Select-Object -Unique).Count -ne 1 -or !$parity[0] -or
    !(Select-String -LiteralPath (Join-Path $base 'verify.log') -Pattern 'gr_verify .*mismatches=0' -Quiet)) {
    throw 'Разошлись serial, parallel и verify'
}

$cases = @(
    @{ Name='sun-ungated'; Case='sun'; File='sun-source.inc'; Before='if (!sun.detailRequested)'; After='if (false)'; Failure='sun detail off' }
    @{ Name='sun-no-fallback'; Case='sun'; File='sun-source.inc'; Before='sun.plan.count = 1;'; After='sun.plan.count = 0;'; Failure='sun fitted/fallback' }
    @{ Name='pointer-alias'; Case='models'; File='visuals-source.inc'; Before='const std::string_view visualKey(visualName.c_str());'; After='static std::unordered_map<const char*, std::string> aliases; const std::string_view visualKey(aliases.try_emplace(visualName.c_str(), visualName.c_str()).first->second);'; Failure='models reused string address' }
    @{ Name='publish-before-gpu'; Case='models'; File='visuals-source.inc'; Before='if (!scene.RegisterMeshes(owner, sources, handles, reason))'; After='for (size_t kind = 0; kind < newModels.size(); ++kind) m_models[kind].merge(newModels[kind]); if (!scene.RegisterMeshes(owner, sources, handles, reason))'; Failure='models publish after retry' }
    @{ Name='details-depend-on-models'; Case='details'; File='visuals-source.inc'; Before='if (m_detailsLoaded && !m_detailsRegistered)'; After='if (m_detailsLoaded && !m_detailsRegistered && (rigidEnabled || skinnedEnabled))'; Failure='details independent registry' }
    @{ Name='missing-bone-bounds'; Case='models'; File='visuals-source.inc'; Before='m_meshBoneBoundSpans[handle] = m_meshBoneBounds[handle];'; After='m_meshBoneBoundSpans[handle] = {};'; Failure='models animated bounds' }
    @{ Name='pose-budget-poison'; Case='poses'; File='visuals-source.inc'; Before='                finalizePoses();'; After='                (void)0;'; Failure='poses invalid capacity' }
    @{ Name='old-detail-bound'; Case='bounds'; File='GameDx12DetailGeometryPolicy.h'; Before='minX = (std::min)(minX, x);'; After='minX = (std::min)(minX, x + 0.25f);'; Failure='detail fade oracle' }
    @{ Name='tearing-in-fullscreen'; Case='pacing'; File='GameDx12PresentationPolicy.h'; Before='fullscreenKnown && !fullscreen'; After='fullscreenKnown'; Failure='pacing mode matrix' }
    @{ Name='telemetry-activity-count'; Case='telemetry'; File='EngineFrameTelemetry.cpp'; Before='CountsScenePresent(native.accepted, native.sceneRecorded, native.draws,'+$lf+'        native.eligible && !isPrecache)'; After='native.active'; Failure='telemetry successful-only count' }
    @{ Name='telemetry-ring-only'; Case='telemetry'; File='EngineFrameTelemetry.cpp'; Before='m_windowAllMs.size() >= m_csvLimit'; After='m_windowAllMs.size() >= kRingCapacity'; Failure='telemetry full window' }
    @{ Name='telemetry-gpu-id'; Case='telemetry'; File='EngineFrameTelemetry.h'; Before='gpuPresent != 0 && gpuPresent == capturedPresent'; After='gpuPresent != 0'; Failure='telemetry GPU ID match' }
)
foreach ($case in $cases) {
    $dir = Build-Fixture $case.Name $case.File $case.Before $case.After
    $mode = if ($case.Case -eq 'poses') { 'serial' } else { $case.Name }
    Invoke-Fixture $dir $case.Case $mode $case.Failure | Tee-Object -FilePath $suite -Append
}

$fault = 'group.ParallelFor(count, grain, [&](uint32_t b, uint32_t e, uint32_t w) { callback(b, e, w); if (b == 0) throw std::runtime_error("fixture GR fault"); });'
$joined = Build-Fixture 'gr-worker-failure' 'gr-source.inc' 'group.ParallelFor(count, grain, callback);' $fault
$result = Invoke-Fixture $joined 'poses' 'parallel' ''
if (!$result.Contains('fixture GR fault') -or !$result.Contains("poses_hash=$($parity[0])")) {
    throw 'GR fallback после присоединения группы не подтверждён'
}
$result | Tee-Object -FilePath $suite -Append

$perturb = 'if (verify && parallelOk && m_poseResults.back().valid) m_poseResults.back().center[0] += 17.0f;' + $lf + '    if (verify && parallelOk)'
$verify = Build-Fixture 'gr-serial-oracle' 'visuals-source.inc' 'if (verify && parallelOk)' $perturb
$result = Invoke-Fixture $verify 'poses' 'verify' ''
if (!$result.Contains('mismatches=1') -or !$result.Contains("poses_hash=$($parity[0])")) {
    throw 'Независимый serial oracle не обнаружил подмену результата'
}
$result | Tee-Object -FilePath $suite -Append
