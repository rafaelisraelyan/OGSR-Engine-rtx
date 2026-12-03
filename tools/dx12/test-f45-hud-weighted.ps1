[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutputDirectory,
    [Parameter(Mandatory)][string]$Archive,
    [Parameter(Mandatory)][string]$DetectorArchive,
    [Parameter(Mandatory)][string]$DetectorConfigs,
    [long]$ArchiveOffset = 432422951
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$engine = Join-Path $root 'ogsr_engine/xr_3da'
$out = New-Item -ItemType Directory -Path $OutputDirectory
$assetSize = 478267
function Asset([string]$ArchivePath, [string]$Entry, [long]$Offset, [int]$Length, [string]$Hash) {
    $path = (Resolve-Path -LiteralPath $ArchivePath).Path
    $bytes = [byte[]]::new($Length)
    $stream = [IO.File]::OpenRead($path)
    try {
        $stream.Position = $Offset
        $stream.ReadExactly($bytes)
    } finally { $stream.Dispose() }
    $actual = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant()
    if ($actual -ne $Hash) { throw "Некорректный SHA-256 диапазона ${Entry}: $actual" }
    @{ archive = $path; vfsEntry = $Entry; offset = $Offset; bytes = $Length; sha256 = $actual; copied = $false }
}
$pm = Asset $Archive 'meshes\weapons\pm\wpn_pm_hud.ogf' $ArchiveOffset $assetSize 'd59dc79ac581c8670691fd6b5ec0ee41830c60ea2835554bc685df16efe872c3'
$detector = Asset $DetectorArchive 'meshes\dynamics\devices\dev_detector_3\dev_detector_3_hud.ogf' 167638472 83681 '0dd00417dd53b3f0fcaa71c6c77f01faf4e2e43c462fe1272000ee2b3044b50c'
$motion = Asset $DetectorArchive 'meshes\dynamics\devices\dev_detector_3\dev_detector_3_hud_animation.omf' 167722153 3883 'e6a9a1d6b4380aad53e2e524d53a367ec112aa0c43a585c546dc8e92dd2dc5b8'
$configs = Asset $DetectorConfigs 'configs\misc\devices.ltx' 3616979 13331 '68ee42a4f36704e31fb2c2584bf3b64e2707a63876daaf042e185af1fceecf9a'

function Source([string]$Name) {
    [IO.File]::ReadAllText((Join-Path $engine $Name)).Replace([string][char]13, '')
}
function Slice([string]$Text, [string]$First, [string]$Next) {
    $begin = $Text.IndexOf($First, [StringComparison]::Ordinal)
    if ($begin -lt 0) { throw "Нет начала блока: $First" }
    $end = $Text.IndexOf($Next, $begin + $First.Length, [StringComparison]::Ordinal)
    if ($end -lt 0) { throw "Нет конца блока: $Next" }
    $Text.Substring($begin, $end - $begin)
}

$head = (& git -C $root rev-parse HEAD).Trim()
$inputs = @(
    'tools/dx12/test-f45-hud-weighted.cpp',
    'tools/dx12/test-f45-hud-weighted.ps1',
    'ogsr_engine/xr_3da/GameDx12GameVisuals.cpp',
    'ogsr_engine/xr_3da/GameDx12GameVisuals.h',
    'ogsr_engine/xr_3da/GameDx12RigidModel.cpp',
    'ogsr_engine/xr_3da/GameDx12Surface.h',
    'ogsr_engine/xr_3da/GameDx12AuxGeometry.h',
    'ogsr_engine/xr_3da/GameDx12AnimatedBounds.h',
    'ogsr_engine/xr_3da/SkeletonMotions.cpp',
    'ogsr_engine/xr_3da/bone.cpp',
    'ogsr_engine/xr_3da/device.cpp',
    'ogsr_engine/xrGame/EliteDetector.cpp',
    'ogsr_engine/Layers/xrRender/SkeletonRigid.cpp',
    'ogsr_engine/Layers/xrRender/SkeletonAnimated.cpp',
    'ogsr_engine/Layers/xrRender/AnimationKeyCalculate.h',
    'ogsr_engine/xrCore/_matrix.h'
)
$run = [ordered]@{
    status = 'RUNNING'
    head = $head
    assets = @($pm, $detector, $motion, $configs)
    standIns = @('camera position/orientation/aspect', 'placement', 'no game object, renderer or VFS session')
    sources = @($inputs | ForEach-Object {
        @{ path = $_; sha256 = (Get-FileHash -LiteralPath (Join-Path $root $_)).Hash }
    })
}
$runPath = Join-Path $out.FullName 'run.json'
$run | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $runPath -Encoding utf8

$visuals = Source 'GameDx12GameVisuals.cpp'
$decl = Slice (Source 'GameDx12GameVisuals.h') '    struct CaptureItem' '    void FinalizePoses'
$implementation = @(
    (Slice $visuals 'bool Finite(float value)' 'uint32_t ParseTraceId'),
    (Slice $visuals 'bool CopyTransform(' 'uint64_t Hash('),
    (Slice $visuals 'GameVisuals::PoseResult GameVisuals::ResolvePose(' 'void GameVisuals::FinalizePoses')
) -join [char]10
[IO.File]::WriteAllText((Join-Path $out.FullName 'hud-pose-declarations.inc'), $decl)
[IO.File]::WriteAllText((Join-Path $out.FullName 'hud-pose-production.inc'), $implementation)
$eliteSource = [IO.File]::ReadAllText((Join-Path $root 'ogsr_engine/xrGame/EliteDetector.cpp'))
$locator = Slice $eliteSource 'void CUIArtefactDetectorElite::GetUILocatorMatrix(' 'void CUIArtefactDetectorElite::Clear()'
[IO.File]::WriteAllText((Join-Path $out.FullName 'detector-locator-production.inc'), $locator)
$parser = Source 'GameDx12RigidModel.cpp'
$vfsWrapper = 'bool ReadSkeletalModel('
$parserEnd = $parser.IndexOf($vfsWrapper, [StringComparison]::Ordinal)
if ($parserEnd -lt 0) { throw 'Не найден VFS wrapper парсера OGF' }
# Компилируется production parser целиком до owner-only VFS wrapper.
[IO.File]::WriteAllText((Join-Path $out.FullName 'hud-ogf-parser.cpp'), $parser.Substring(0, $parserEnd) + "}`n#endif`n")

$vc = 'C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/VC/Tools/MSVC/14.44.35207'
$kit = 'C:/Program Files (x86)/Windows Kits/10'
$sdk = '10.0.26100.0'
$env:INCLUDE = "$vc/include;$kit/Include/$sdk/ucrt;$kit/Include/$sdk/shared;$kit/Include/$sdk/um"
$env:LIB = "$vc/lib/x64;$kit/Lib/$sdk/ucrt/x64;$kit/Lib/$sdk/um/x64"
$cl = "$vc/bin/HostX64/x64/cl.exe"
$defines = @('NDEBUG','NOMINMAX','_WINDOWS','_MBCS','_CRT_SECURE_NO_WARNINGS','XRGAME_STATIC','XRENGINE_STATIC',
    'XRRENDER_STATIC','XRCORE_STATIC','XRCDB_STATIC','XRSOUND_STATIC','XR_PARTICLES_STATIC',
    'OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE')
$include = @($out.FullName, $engine, "$root/ogsr_engine/xrCore", "$root/3rd_party/Src/D3DX",
    "$root/3rd_party/Src/Tracy/public", "$root/3rd_party/Src/DirectXMath/DirectXMath/Inc",
    "$root/ogsr_engine/Layers/xrRenderDX12")
$arguments = @('/nologo','/EHsc','/std:c++20','/utf-8','/MT','/O2','/Gy','/Zc:__cplusplus','/showIncludes')
$arguments += @($defines | ForEach-Object { "/D$_" })
$arguments += @($include | ForEach-Object { '/I"' + $_ + '"' })
$arguments += @('"' + (Join-Path $PSScriptRoot 'test-f45-hud-weighted.cpp') + '"',
    'hud-ogf-parser.cpp', '/Fe:hud-weighted.exe', '/link', '/OPT:REF')
$arguments -join [char]10 | Set-Content -LiteralPath (Join-Path $out.FullName 'fixture.rsp') -Encoding utf8
$run.compiler = @{
    exe = $cl
    include = $env:INCLUDE
    lib = $env:LIB
    version = [Diagnostics.FileVersionInfo]::GetVersionInfo($cl).FileVersion
}
$run | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $runPath -Encoding utf8

Push-Location -LiteralPath $out.FullName
try {
    & $cl '@fixture.rsp' *> build.log
    if ($LASTEXITCODE -ne 0) {
        $run.status = 'MSVC_FAILED'
        Get-Content -LiteralPath build.log -Tail 22 | Out-Host
        throw "MSVC завершился с кодом $LASTEXITCODE"
    }
    $cases = [ordered]@{
        'production' = 'PASS '
        'reuse-first-bone' = 'FAIL production weighted HUD position'
        'missing-camera-placement' = 'FAIL production weighted HUD position'
        'reciprocal-aspect' = 'FAIL HUD independent clip oracle'
        'replace-previous' = 'FAIL HUD previous projection'
        'use-skin-locator' = 'FAIL detector raw cover locator'
    }
    foreach ($case in $cases.GetEnumerator()) {
        $log = "$($case.Key).log"
        & .\hud-weighted.exe $pm.archive $ArchiveOffset $assetSize $case.Key $detector.archive $configs.archive *> $log
        $exitCode = $LASTEXITCODE
        $summary = (Get-Content -LiteralPath $log -Raw).Trim()
        $expectedExitCode = if ($case.Key -eq 'production') { 0 } else { 1 }
        "$($case.Key) exit=$exitCode $summary" | Tee-Object -FilePath suite.log -Append
        if ($exitCode -ne $expectedExitCode -or !$summary.Contains($case.Value)) {
            $run.status = 'FIXTURE_FAILED'
            throw "Контракт $($case.Key) не подтвержден"
        }
    }
    $run.status = 'PASS'
} finally {
    Pop-Location
    $run | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $runPath -Encoding utf8
}
