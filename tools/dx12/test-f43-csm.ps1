[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutputDirectory,
    [switch]$Sequential,
    [switch]$DescriptorTestsOnly,
    [switch]$CsmWarpOnly,
    [switch]$BuildOnly,
    [ValidateSet('banked-parity','fixed-recording','scalable','adaptive-runtime','shadow-cache','clustered-lighting','page-table','continuous-1','continuous-2','continuous-3','continuous-banked-1','legacy-diagnostic','adaptive-runtime-continuous','shadow-cache-continuous','clustered-lighting-continuous','point-face-continuous','detail-casters','animated-adaptive-cache','present-lifecycle','water-sections','solar-plane','solar-plane-r5','solar-plane-mutation')][string]$WarpCase,
    [string]$JobLibrary,
    [ValidateNotNullOrEmpty()][string]$WaterSourceRef
)

$ErrorActionPreference = 'Stop'
if ($BuildOnly) { $CsmWarpOnly = $true }
if ($DescriptorTestsOnly -and $CsmWarpOnly) { throw 'Выберите один режим тестирования.' }
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$engine = Join-Path $root 'ogsr_engine/xr_3da'
$compositionSource = @()
$nativeFile = 'GameDx12NativeFrame.cpp'
$sceneFile = 'GameDx12StaticScene.cpp'
if ($PSBoundParameters.ContainsKey('WaterSourceRef')) {
    if ($WarpCase -ne 'water-sections' -or $DescriptorTestsOnly) {
        throw 'WaterSourceRef доступен только для -WarpCase water-sections.'
    }
    $gitExe = (Get-Command git -CommandType Application | Select-Object -First 1).Source
    $sourceCommit = & $gitExe -C $root rev-parse --verify --end-of-options "${WaterSourceRef}^{commit}"
    if ($LASTEXITCODE -ne 0 -or $sourceCommit -cnotmatch '^[0-9a-f]{40}$') {
        throw "Не удалось определить коммит WaterSourceRef: $WaterSourceRef"
    }
    function Get-WaterBlobId([string]$Name) {
        $id = & $gitExe -C $root rev-parse --verify --end-of-options "${sourceCommit}:ogsr_engine/xr_3da/$Name"
        if ($LASTEXITCODE -ne 0 -or $id -cnotmatch '^[0-9a-f]{40}$') {
            throw "В коммите $sourceCommit отсутствует файл ogsr_engine/xr_3da/$Name."
        }
        $id
    }
    function Read-WaterBlob([string]$Id) {
        $start = [Diagnostics.ProcessStartInfo]::new()
        $start.FileName = $gitExe
        $start.Arguments = "cat-file blob $Id"
        $start.WorkingDirectory = $root
        $start.UseShellExecute = $false
        $start.RedirectStandardOutput = $true
        $start.StandardOutputEncoding = [Text.Encoding]::UTF8
        $process = [Diagnostics.Process]::Start($start)
        try {
            $source = $process.StandardOutput.ReadToEnd()
            $process.WaitForExit()
            if ($process.ExitCode -ne 0) { throw "Не удалось прочитать Git blob $Id." }
            $source
        } finally {
            $process.Dispose()
        }
    }
    $nativeBlob = Get-WaterBlobId $nativeFile
    $sceneBlob = Get-WaterBlobId $sceneFile
    $native = Read-WaterBlob $nativeBlob
    $scene = Read-WaterBlob $sceneBlob
    if ($native.Contains('m_displayPass')) {
        $compositionBlob = Get-WaterBlobId 'GameDx12FrameComposition.cpp'
    }

    # NativeFrame компилируется с общими заголовками fixture. Сверяем точные
    # байты заголовков shader/ABI и локальные транзитивные include NativeFrame.
    $includePattern = '(?m)^[ \t]*#[ \t]*include[ \t]*"(GameDx12\w+\.h)"'
    $headers = [Collections.Generic.Queue[string]]::new()
    foreach ($name in 'GameDx12NativeFrame.h', 'GameDx12WaterHlsl.h', 'GameDx12ShadowFilterHlsl.h') {
        $headers.Enqueue($name)
    }
    foreach ($match in [regex]::Matches($native, $includePattern)) { $headers.Enqueue($match.Groups[1].Value) }
    $checked = [Collections.Generic.List[string]]::new()
    while ($headers.Count) {
        $name = $headers.Dequeue()
        if ($checked.Contains($name)) { continue }
        $headerPath = Join-Path $engine $name
        $pinnedId = Get-WaterBlobId $name
        $workingId = & $gitExe -C $root hash-object --no-filters -- $headerPath
        if ($LASTEXITCODE -ne 0 -or $workingId -cne $pinnedId) {
            throw "Заголовок ogsr_engine/xr_3da/$name отличается от версии в коммите $sourceCommit."
        }
        $checked.Add($name)
        foreach ($match in [regex]::Matches((Get-Content -LiteralPath $headerPath -Raw), $includePattern)) {
            $headers.Enqueue($match.Groups[1].Value)
        }
    }
    Write-Host "WaterSourceRef ${sourceCommit}: $nativeFile=$nativeBlob $sceneFile=$sceneBlob"
    Write-Host "WaterSourceRef headers: $($checked -join ', ')"
} else {
    $native = Get-Content -LiteralPath (Join-Path $engine $nativeFile) -Raw
    $scene = Get-Content -LiteralPath (Join-Path $engine $sceneFile) -Raw
    $compositionSource = @((Join-Path $engine 'GameDx12FrameComposition.cpp'))
}
$output = New-Item -ItemType Directory -Path $OutputDirectory
if ($compositionBlob) {
    $compositionPath = Join-Path $output.FullName 'GameDx12FrameComposition.cpp'
    Read-WaterBlob $compositionBlob | Set-Content -LiteralPath $compositionPath -Encoding utf8
    $compositionSource = @($compositionPath)
    Write-Host "WaterSourceRef composition=$compositionBlob"
}
$math = Join-Path $root '3rd_party/Src/DirectXMath/DirectXMath/Inc'
$gr = Join-Path $root 'ogsr_engine/Layers/JobSystem'
$vc = 'C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/VC/Tools/MSVC/14.44.35207'
$kit = 'C:/Program Files (x86)/Windows Kits/10'
$sdk = '10.0.26100.0'
$env:INCLUDE = "$vc/include;$kit/Include/$sdk/ucrt;$kit/Include/$sdk/shared;$kit/Include/$sdk/um;$kit/Include/$sdk/winrt"
$env:LIB = "$vc/lib/x64;$kit/Lib/$sdk/ucrt/x64;$kit/Lib/$sdk/um/x64"
$cl = "$vc/bin/HostX64/x64/cl.exe"
$common = '/nologo','/EHsc','/std:c++20','/utf-8','/MT','/O2','/DNOMINMAX',"/I$engine","/I$math"
$fixtureIncludes = "#include <windows.h>" + [Environment]::NewLine + "void Msg(const char* format, ...);"
$native = $native.Replace('#include "stdafx.h"', $fixtureIncludes)
$nativePath = Join-Path $output.FullName 'GameDx12NativeFrame.cpp'
$native | Set-Content -LiteralPath $nativePath -Encoding utf8
# Компилируем те же объявления C++ и HLSL, которые использует игровой проход.
$patterns = @(
    '(?s)constexpr uint32_t kLocalShadowLayers = .*?static_assert\(kFrameConstantsSize == \d+\);',
    '(?s)constexpr const char\* kFrameShaderConstants = R"\(.*?\)";',
    '(?s)constexpr const char\* kAuxVertexShader = R"\(.*?\)";',
    '(?s)const std::string kScenePixelShader = std::string\(R"\(.*?\)";'
)
$declarations = foreach ($pattern in $patterns) {
    $match = [regex]::Match($scene, $pattern)
    if (!$match.Success) { throw "Не найдено объявление для проверки GPU: $pattern" }
    $match.Value
}
(@('#include "GameDx12ShadowFilterHlsl.h"', '#include "GameDx12HudLightingHlsl.h"') + $declarations -join [Environment]::NewLine) | Set-Content -LiteralPath "$($output.FullName)/production-shadow.inc" -Encoding utf8
if (!$JobLibrary) { $JobLibrary = "$gr/x64/ReleaseDX12/gr_job_system.lib" }
$common += "/I$($output.FullName)"
if ($WarpCase -eq 'fixed-recording') {
    $baseline = '0c9583983e4602d4f6828bf1b37926a36a44cb0a'
    $scenePath = "${baseline}:ogsr_engine/xr_3da/$sceneFile"
    $baselineBlob = & git -C $root rev-parse --verify --end-of-options $scenePath
    if ($LASTEXITCODE -ne 0 -or $baselineBlob -cnotmatch '^[0-9a-f]{40}$') {
        throw "Не найден production baseline fixed shadow recording: $scenePath"
    }
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = (Get-Command git -CommandType Application | Select-Object -First 1).Source
    $start.Arguments = "cat-file blob $baselineBlob"
    $start.WorkingDirectory = $root
    $start.UseShellExecute = $false
    $start.RedirectStandardOutput = $true
    $start.StandardOutputEncoding = [Text.Encoding]::UTF8
    $process = [Diagnostics.Process]::Start($start)
    try {
        $baselineScene = $process.StandardOutput.ReadToEnd()
        $process.WaitForExit()
        if ($process.ExitCode -ne 0) { throw "Не прочитан baseline fixed shadow recording: $baselineBlob" }
    } finally {
        $process.Dispose()
    }
    $transitionPattern = '(?ms)^    const auto transitionShadows = .*?^    };\n'
    $recordPattern = '(?ms)^    else if \(passCount != 0 && recording\.UsesShadowLists\(\)\)\n.*?(?=^    std::memcpy\(frameDestination \+ offsetof\(SceneFrameConstants, sunCasterCounts\),)'
    $transitions = [regex]::Matches($baselineScene, $transitionPattern)
    $recording = [regex]::Matches($baselineScene, $recordPattern)
    if ($transitions.Count -ne 1 -or $recording.Count -ne 1) {
        throw 'Границы исходной записи fixed shadows отсутствуют или неоднозначны.'
    }
    $baselinePath = Join-Path $output.FullName 'fixed-shadow-baseline.inc'
    [IO.File]::WriteAllText($baselinePath, ($transitions[0].Value + "    if (false) {}`n" + $recording[0].Value))
    $baselineHash = (Get-FileHash -LiteralPath $baselinePath -Algorithm SHA256).Hash
    Write-Host "Fixed shadow baseline commit=$baseline blob=$baselineBlob generated_sha256=$baselineHash"
    $common += '/DOGSR_TEST_FIXED_SHADOW_RECORDING'
}
$warpArgs = @()
if ($Sequential) { $warpArgs = @('--sequential') }
if ($WarpCase) { $warpArgs = @("--$WarpCase") }
Push-Location -LiteralPath $output.FullName
try {
    if ($DescriptorTestsOnly) {
        & $cl @common "$PSScriptRoot/test-f43-shadow-descriptors.cpp" /Fe:shadow-descriptors.exe 2>&1 |
            Tee-Object -FilePath shadow-descriptors-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./shadow-descriptors.exe 2>&1 | Tee-Object -FilePath shadow-descriptors.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        $warpArgs = @('--page-table')
    }
    elseif (!$CsmWarpOnly -and !$WarpCase) {
        & $cl @common "$PSScriptRoot/test-f43-csm-math.cpp" /Fe:csm-math.exe 2>&1 | Tee-Object -FilePath math-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./csm-math.exe 2>&1 | Tee-Object -FilePath math.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & $cl @common "$PSScriptRoot/test-f43-local-shadow.cpp" /Fe:local-shadow.exe 2>&1 | Tee-Object -FilePath local-shadow-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./local-shadow.exe 2>&1 | Tee-Object -FilePath local-shadow.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & $cl @common "$PSScriptRoot/test-f43-csm-sampling-reference.cpp" /Fe:csm-reference.exe 2>&1 | Tee-Object -FilePath csm-reference-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./csm-reference.exe 2>&1 | Tee-Object -FilePath csm-reference.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & $cl @common "$PSScriptRoot/test-f44-particle-packets.cpp" /Fe:particle-packets.exe 2>&1 | Tee-Object -FilePath particle-packets-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./particle-packets.exe 2>&1 | Tee-Object -FilePath particle-packets.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & $cl @common "$PSScriptRoot/test-f44-particle-draw-plan.cpp" /Fe:particle-draw-plan.exe 2>&1 | Tee-Object -FilePath particle-draw-plan-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./particle-draw-plan.exe 2>&1 | Tee-Object -FilePath particle-draw-plan.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & $cl @common "$PSScriptRoot/test-f44-particle-materials.cpp" /Fe:particle-materials.exe 2>&1 | Tee-Object -FilePath particle-materials-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./particle-materials.exe 2>&1 | Tee-Object -FilePath particle-materials.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & $cl @common "$PSScriptRoot/test-f45-ui-commands.cpp" /Fe:ui-commands.exe 2>&1 | Tee-Object -FilePath ui-commands-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./ui-commands.exe 2>&1 | Tee-Object -FilePath ui-commands.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & $cl @common "$PSScriptRoot/test-f43-pcf-pairs.cpp" /Fe:pcf-pairs.exe 2>&1 | Tee-Object -FilePath pcf-pairs-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./pcf-pairs.exe 2>&1 | Tee-Object -FilePath pcf-pairs.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & $cl @common "$PSScriptRoot/test-f43-adaptive-shadow.cpp" /Fe:adaptive-shadow.exe 2>&1 | Tee-Object -FilePath adaptive-shadow-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./adaptive-shadow.exe 2>&1 | Tee-Object -FilePath adaptive-shadow.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & $cl @common "$PSScriptRoot/test-f43-shadow-pages.cpp" /Fe:shadow-pages.exe 2>&1 | Tee-Object -FilePath shadow-pages-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./shadow-pages.exe 2>&1 | Tee-Object -FilePath shadow-pages.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & $cl @common "$PSScriptRoot/test-f43-shadow-page-resources-warp.cpp" /Fe:shadow-page-resources-warp.exe /link d3d12.lib dxgi.lib dxguid.lib 2>&1 | Tee-Object -FilePath shadow-page-resources-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./shadow-page-resources-warp.exe 2>&1 | Tee-Object -FilePath shadow-page-resources-warp.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & $cl @common "$PSScriptRoot/test-f43-local-light-capture.cpp" /Fe:local-light-capture.exe 2>&1 | Tee-Object -FilePath local-light-capture-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./local-light-capture.exe 2>&1 | Tee-Object -FilePath local-light-capture.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & $cl @common "$PSScriptRoot/test-f43-shadow-address.cpp" /Fe:shadow-address.exe 2>&1 | Tee-Object -FilePath shadow-address-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./shadow-address.exe 2>&1 | Tee-Object -FilePath shadow-address.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
    }
    if (!$BuildOnly -and $WarpCase -eq 'scalable') {
        & $cl @common "$PSScriptRoot/test-f43-shadow-schedule.cpp" /Fe:shadow-schedule.exe 2>&1 |
            Tee-Object -FilePath shadow-schedule-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./shadow-schedule.exe 2>&1 | Tee-Object -FilePath shadow-schedule.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
    }
    if (!$BuildOnly -and $WarpCase -eq 'adaptive-runtime') {
        & $cl @common "$PSScriptRoot/test-f43-adaptive-runtime.cpp" /Fe:adaptive-runtime.exe 2>&1 |
            Tee-Object -FilePath adaptive-runtime-build.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        & ./adaptive-runtime.exe 2>&1 | Tee-Object -FilePath adaptive-runtime.log
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
    }
    $argsForWarp = '/DOGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE',"/I$gr/include",
        "$PSScriptRoot/test-f43-csm-warp.cpp",$nativePath
    $argsForWarp += $compositionSource
    $argsForWarp += '/Fe:csm-warp.exe','/link',
        $JobLibrary,'d3d12.lib','dxgi.lib','d3dcompiler.lib','dxguid.lib','user32.lib'
    if ($env:OGSR_BH_BUDGET_GUARD) {
        & $env:OGSR_BH_BUDGET_GUARD -Phase 'gpu/csm-compile-link' -ProjectedBytes 32MB
    }
    & $cl @common @argsForWarp 2>&1 | Tee-Object -FilePath warp-build.log
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    if ($BuildOnly) { exit 0 }
    if ($env:OGSR_BH_BUDGET_GUARD) {
        & $env:OGSR_BH_BUDGET_GUARD -Phase 'gpu/csm-warp' -ProjectedBytes 64MB
    }
    & ./csm-warp.exe @warpArgs 2>&1 | Tee-Object -FilePath warp.log
    exit $LASTEXITCODE
} finally {
    Pop-Location
}
