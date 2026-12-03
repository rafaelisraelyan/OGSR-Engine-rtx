[CmdletBinding()]
param([Parameter(Mandatory)][string]$OutputDirectory)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
$out = New-Item -ItemType Directory -Path $OutputDirectory
$engine = Join-Path $root 'ogsr_engine/xr_3da'
$jobs = Join-Path $root 'ogsr_engine/Layers/JobSystem'
$fixture = Join-Path $PSScriptRoot 'test-f45-world-hud-gr.cpp'
$prep = Join-Path $engine 'GameDx12ParticlePreparation.cpp'
$ranges = Join-Path $engine 'GameDx12J2APreparation.cpp'
$jobSources = @('src/JobSystem.cpp', 'src/JobGroup.cpp', 'src/EnkiBackend.cpp',
    'src/CpuTopology.cpp', 'thirdparty/enkiTS/src/TaskScheduler.cpp') |
    ForEach-Object { Join-Path $jobs $_ }
$vc = 'C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/VC/Tools/MSVC/14.44.35207'
$kit = 'C:/Program Files (x86)/Windows Kits/10'
$sdk = '10.0.26100.0'
$compiler = Join-Path $vc 'bin/Hostx64/x64/cl.exe'
$checks = @($fixture, $prep, $ranges, (Join-Path $engine 'GameDx12J2APreparation.h'),
    (Join-Path $engine 'GameDx12HudParticleCapture.h'), (Join-Path $engine 'GameDx12ParticleRenderer.h'),
    (Join-Path $engine 'GameDx12ParticlePackets.h'), (Join-Path $engine 'GameDx12ParticleMaterials.h'),
    (Join-Path $engine 'GameDx12SubmissionOrder.h')) + $jobSources
$free = @{ C = [IO.DriveInfo]::new('C').AvailableFreeSpace; D = [IO.DriveInfo]::new('D').AvailableFreeSpace }
$flags = @('/nologo', '/std:c++20', '/utf-8', '/EHsc', '/O2', '/MT', '/W4', '/DNOMINMAX',
    '/D_CRT_SECURE_NO_WARNINGS', '/DOGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE',
    "/I$($out.FullName)", "/I$engine", "/I$root/ogsr_engine/Layers/xrRenderDX12",
    "/I$root/3rd_party/Src/DirectXMath/DirectXMath/Inc", "/I$jobs/include",
    "/I$jobs/thirdparty/enkiTS/src")
$manifestPath = Join-Path $out.FullName 'manifest.json'
$manifest = [ordered]@{
    task = 'F44-F45-BODY-FINAL'; run = 'stage3-world-hud-gr'; at = Get-Date -Format o
    owner = 'Codex / OGSR'; retention = 'Active'; worktree = $root; head = (git -C $root rev-parse HEAD)
    scope = 'Original GR scheduler and native preparation from already captured World/HUD inputs. Synthetic capture records; no live game, VFS or GPU.'
    compiler = $compiler; sdk = $sdk; flags = $flags; peakForecastBytes = 64MB; freeBytes = $free
    sourceInputs = @(Get-FileHash -LiteralPath $checks | Select-Object Path, Hash)
    status = 'RUNNING'; workers = @()
}
$manifest | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $manifestPath -Encoding utf8NoBOM

function Slice([string]$Text, [string]$Begin, [string]$End) {
    $start = $Text.IndexOf($Begin, [StringComparison]::Ordinal)
    if ($start -lt 0) { throw "Missing source anchor $Begin" }
    $stop = $Text.IndexOf($End, $start + $Begin.Length, [StringComparison]::Ordinal)
    if ($stop -lt 0) { throw "Missing source anchor $End" }
    $Text.Substring($start, $stop - $start)
}

$saved = @{ INCLUDE = $env:INCLUDE; LIB = $env:LIB; TEMP = $env:TEMP; TMP = $env:TMP; OGSR_DX12_GAME_GR_WORKERS = $env:OGSR_DX12_GAME_GR_WORKERS }
Push-Location -LiteralPath $out.FullName
try {
    if ($free.C -lt 100GB + 64MB -or $free.D -lt 100GB + 64MB) { throw 'SSD reserve' }
    $env:INCLUDE = "$vc/include;$kit/Include/$sdk/ucrt;$kit/Include/$sdk/shared;$kit/Include/$sdk/um;$kit/Include/$sdk/winrt"
    $env:LIB = "$vc/lib/x64;$kit/Lib/$sdk/ucrt/x64;$kit/Lib/$sdk/um/x64"
    $env:TEMP = $env:TMP = $out.FullName
    $grSource = (Get-Content -LiteralPath $ranges -Raw -Encoding UTF8).Replace("`r`n", "`n")
    $prepSource = (Get-Content -LiteralPath $prep -Raw -Encoding UTF8).Replace("`r`n", "`n")
    @(
        'namespace {'
        (Slice $grSource 'gr::jobs::JobSystem g_j2aJobs;' 'const char* LookupStatusName(')
        (Slice $grSource 'bool EnsureJobs(' 'uint64_t Fnv1a(')
        '}'
        (Slice $grSource 'bool GameDx12GR_RunRanges(' '#endif // OGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE')
    ) | Set-Content -LiteralPath 'gr-ranges-source.inc' -Encoding utf8NoBOM
    # Extract the packet builders. Owner diagnostics depend on live Device state.
    (@('namespace {', 'using namespace gameparticle12;',
        (Slice $prepSource 'const char* PrepareGeometry(' 'std::optional<gameparticle12::RenderInput> CaptureNativeParticles')) -join "`n") |
        Set-Content -LiteralPath 'particle-preparation-source.inc' -Encoding utf8NoBOM
    $manifest.extractedInputs = @(Get-FileHash -LiteralPath 'gr-ranges-source.inc','particle-preparation-source.inc' | Select-Object Path, Hash)
    & $compiler @flags /Bv /showIncludes $fixture @jobSources /Fe:world-hud-gr.exe *> build.log
    $manifest.buildExit = $LASTEXITCODE
    if ($manifest.buildExit -ne 0) { Get-Content -LiteralPath 'build.log' -Tail 16; throw 'GR fixture compile' }
    $manifest.binarySHA256 = (Get-FileHash -LiteralPath 'world-hud-gr.exe').Hash
    foreach ($count in 0, 3) {
        $env:OGSR_DX12_GAME_GR_WORKERS = "$count"
        $log = "workers-$count.log"
        & ./world-hud-gr.exe *> $log
        $exitCode = $LASTEXITCODE
        $manifest.workers += @{ count = $count; exitCode = $exitCode; log = $log; sha256 = (Get-FileHash -LiteralPath $log).Hash }
        Get-Content -LiteralPath $log
        if ($exitCode -ne 0) { throw "GR fixture workers=$count" }
    }
    foreach ($item in $manifest.sourceInputs) {
        if ((Get-FileHash -LiteralPath $item.Path).Hash -ne $item.Hash) { throw "Source changed: $($item.Path)" }
    }
    $manifest.status = 'PASS'
} finally {
    if ($manifest.status -eq 'RUNNING') { $manifest.status = 'FAIL' }
    $manifest.end = Get-Date -Format o
    $manifest | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $manifestPath -Encoding utf8NoBOM
    Pop-Location
    foreach ($key in $saved.Keys) { [Environment]::SetEnvironmentVariable($key, $saved[$key]) }
}
