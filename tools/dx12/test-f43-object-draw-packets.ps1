[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutputDirectory,
    [Parameter(Mandatory)][string]$JobLibrary,
    [string]$IntermediateSource,
    [ValidateSet('ObjectPackets', 'DynamicShadowView')][string]$Gate = 'ObjectPackets'
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
$dynamicGate = $Gate -eq 'DynamicShadowView'
$baseline = if ($dynamicGate) { 'b756848dd3b6e3961751d7729f05ad9a65e11efc' } else { 'a1a229dddaa78817fbdce5765cebbfd8b07bb062' }
if (!$dynamicGate -and !$IntermediateSource) { throw 'ObjectPackets требует -IntermediateSource для ARCH-1c.' }
if ($dynamicGate -and $IntermediateSource) { throw 'DynamicShadowView сравнивает ARCH-4c с Git baseline ARCH-4b.' }
$git = (Get-Command git -CommandType Application | Select-Object -First 1).Source
$engine = Join-Path $root 'ogsr_engine/xr_3da'
$lf = [string][char]10

function Get-BlobId([string]$Name) {
    $id = & $git -C $root rev-parse --verify --end-of-options "${baseline}:ogsr_engine/xr_3da/$Name"
    if ($LASTEXITCODE -ne 0 -or $id -cnotmatch '^[0-9a-f]{40}$') { throw "Не найден baseline blob для $Name." }
    $id
}

function Get-Sha256([byte[]]$Bytes) {
    $algorithm = [Security.Cryptography.SHA256]::Create()
    try { [Convert]::ToHexString($algorithm.ComputeHash($Bytes)) }
    finally { $algorithm.Dispose() }
}

function Read-Blob([string]$Name) {
    $id = Get-BlobId $Name
    $info = [Diagnostics.ProcessStartInfo]::new($git)
    $info.WorkingDirectory = $root
    $info.Arguments = "cat-file blob $id"
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $process = [Diagnostics.Process]::Start($info)
    $bytes = [IO.MemoryStream]::new()
    try {
        $process.StandardOutput.BaseStream.CopyTo($bytes)
        $process.WaitForExit()
        if ($process.ExitCode -ne 0) { throw "Не удалось прочитать baseline $Name." }
        $content = $bytes.ToArray()
        @{
            Blob = $id
            Sha256 = Get-Sha256 $content
            Text = [Text.Encoding]::UTF8.GetString($content).Replace("`r`n", "`n")
        }
    } finally {
        $bytes.Dispose()
        $process.Dispose()
    }
}

function Read-WorkingSource([string]$Path) {
    $content = [IO.File]::ReadAllBytes($Path)
    $blob = & $git -C $root hash-object --no-filters -- $Path
    if ($LASTEXITCODE -ne 0 -or $blob -cnotmatch '^[0-9a-f]{40}$') { throw "Не определён Git blob файла $Path." }
    $sha256 = Get-Sha256 $content
    if ((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -cne $sha256) {
        throw "Исходник изменился во время чтения: $Path."
    }
    @{
        Blob = $blob
        Sha256 = $sha256
        Text = [Text.Encoding]::UTF8.GetString($content).Replace("`r`n", "`n")
    }
}

function Extract([string]$Text, [string]$From, [string]$To, [switch]$IncludeEnd) {
    $start = $Text.IndexOf($From, [StringComparison]::Ordinal)
    if ($start -lt 0) { throw "Не найдено начало: $From" }
    $end = $Text.IndexOf($To, $start + $From.Length, [StringComparison]::Ordinal)
    if ($end -lt 0) { throw "Не найден конец: $To" }
    if ($IncludeEnd) { $end += $To.Length }
    $Text.Substring($start, $end - $start)
}

function Extract-Variant([string]$Scene, [string]$Types) {
    $firstPacket = if ($Types.Contains('    using ShadowObjectPacket')) {
        '    using ShadowObjectPacket'
    } else {
        '    struct ShadowObjectPacket'
    }
    $objectLoop = "    if (validExtras)$lf    {$lf        uint32_t next = poseCount;"
    [ordered]@{
        'packet-types.inc' = Extract $Types $firstPacket '    struct Buffer12'
        'packet-culling.inc' = Extract $Scene 'bool SphereInside(' 'struct LocalShadowViews'
        'packet-clear.inc' = Extract $Scene 'void GameDx12StaticScene12::FramePreparation::Clear()' 'GameDx12StaticScene12::SunFrame GameDx12StaticScene12::CaptureSunFrame'
        'packet-preparation.inc' = Extract $Scene '    const bool validExtras = extras.session' '    stats.cull_ms = Ms(cullStart);' -IncludeEnd
        'packet-deferred.inc' = Extract $Scene '    struct DeferredDraw' '    ID3D12PipelineState* boundPipeline'
        'packet-color.inc' = (Extract $Scene $objectLoop '        for (const auto& group : extras.details)') + '    }' + $lf
        'packet-gr.inc' = $ranges
    }
}

# Общие зависимости для всех вариантов сверяются побайтно с baseline.
$sourceHashes = [ordered]@{}
$sharedIncludes = @()
foreach ($name in 'GameDx12AuxGeometry.h', 'GameDx12AnimatedBounds.h', 'GameDx12Surface.h', 'GameDx12DeferredPass.h',
                  'GameDx12ShadowCullMask.h', 'GameDx12J2APreparation.h', 'GameDx12J2APreparation.cpp') {
    $path = Join-Path $engine $name
    $source = Read-WorkingSource $path
    if ($source.Blob -cne (Get-BlobId $name)) { throw "Разошлась общая зависимость $name." }
    $sourceHashes[$path] = $source.Sha256
    "SOURCE shared $name $($source.Blob) $($source.Sha256)"
    if ($name.EndsWith('.h')) { $sharedIncludes += $path }
}
$ranges = Extract (Read-Blob 'GameDx12J2APreparation.cpp').Text 'bool GameDx12GR_RunRanges(' 'void GameDx12J2A_Shutdown()'
$baseScene = Read-Blob 'GameDx12StaticScene.cpp'
$baseTypes = Read-Blob 'GameDx12StaticScene.h'
$scenePath = Join-Path $engine 'GameDx12StaticScene.cpp'
$typesPath = Join-Path $engine 'GameDx12StaticScene.h'
$candidateGeometryPath = Join-Path $engine 'GameDx12ObjectGeometry.h'
$candidatePacketsPath = Join-Path $engine 'GameDx12ObjectDrawPackets.h'
$candidateViewPath = Join-Path $engine 'GameDx12ShadowViewPreparation.h'
$helperPaths = @($candidateGeometryPath, $candidatePacketsPath)
$inputPaths = @($scenePath, $typesPath) + $helperPaths
if ($dynamicGate) {
    $inputPaths += $candidateViewPath
    $helperPaths += $candidateViewPath
} else {
    $intermediatePath = (Resolve-Path -LiteralPath $IntermediateSource).Path
    $inputPaths += $intermediatePath
}
$workingSources = [ordered]@{}
foreach ($path in $inputPaths) {
    $source = Read-WorkingSource $path
    $workingSources[$path] = $source
    $sourceHashes[$path] = $source.Sha256
}
foreach ($path in $helperPaths) {
    $source = $workingSources[$path]
    "SOURCE helper $(Split-Path -Leaf $path) $($source.Blob) $($source.Sha256)"
}
$candidateScene = $workingSources[$scenePath]
$candidateTypes = $workingSources[$typesPath]
if ($dynamicGate) {
    foreach ($path in $typesPath, $candidateGeometryPath, $candidatePacketsPath) {
        if ($workingSources[$path].Blob -cne (Get-BlobId (Split-Path -Leaf $path))) {
            throw "ARCH-4c изменил общий вход baseline: $path."
        }
    }
    $verifyStart = '            if (grMode == renderprep12::Mode::Verify)'
    $verifyEnd = '                stats.grMode = "static-verify";'
    $legacyStart = '        if (part != ShadowDrawPart::Static && dynamic && validExtras && pipelines.aux)'
    $legacyEnd = '        if (projection < sunDetails.size()'
    foreach ($markers in @(@($verifyStart, $verifyEnd), @($legacyStart, $legacyEnd))) {
        $reference = Extract $baseScene.Text $markers[0] $markers[1]
        if ((Extract $candidateScene.Text $markers[0] $markers[1]) -cne $reference) {
            throw "ARCH-4c изменил независимый путь: $($markers[0])."
        }
        "SOURCE independent $($markers[0].Trim()) $(Get-Sha256 ([Text.Encoding]::UTF8.GetBytes($reference)))"
    }
    $shadowDefines = @('/DOGSR_OBJECT_PACKET_MODULE', '/DOGSR_DYNAMIC_SHADOW_GATE')
    $variants = [ordered]@{
        baseline = @{Define=$shadowDefines; Scene=$baseScene; Types=$baseTypes;
            Includes=@($candidateGeometryPath, $candidatePacketsPath)}
        candidate = @{Define=($shadowDefines + '/DOGSR_DYNAMIC_SHADOW_VIEW_MODULE'); Scene=$candidateScene;
            Types=$candidateTypes; Includes=$helperPaths}
    }
    $passMarker = 'PASS native dynamic shadow view parity'
} else {
    $variants = [ordered]@{
        baseline = @{Define=$null; Scene=$baseScene; Types=$baseTypes; Includes=@()}
        intermediate = @{Define='/DOGSR_OBJECT_GEOMETRY_MODULE'; Scene=$workingSources[$intermediatePath];
            Types=$baseTypes; Includes=@($candidateGeometryPath)}
        candidate = @{Define='/DOGSR_OBJECT_PACKET_MODULE'; Scene=$candidateScene;
            Types=$candidateTypes; Includes=$helperPaths}
    }
    $passMarker = 'PASS native object color and shadow packet parity'
}

$jobs = (Resolve-Path -LiteralPath $JobLibrary).Path
$fixture = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot 'test-f43-object-draw-packets.cpp')).Path
foreach ($path in $jobs, $fixture, $PSCommandPath) {
    $sourceHashes[$path] = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    "INPUT $(Split-Path -Leaf $path) $($sourceHashes[$path])"
}
$gr = Join-Path $root 'ogsr_engine/Layers/JobSystem'
$dx = Join-Path $root 'ogsr_engine/Layers/xrRenderDX12'
$math = Join-Path $root '3rd_party/Src/DirectXMath/DirectXMath/Inc'
$vc = 'C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/VC/Tools/MSVC/14.44.35207'
$kit = 'C:/Program Files (x86)/Windows Kits/10'
$sdk = '10.0.26100.0'
$sharedIncludes += Join-Path $math 'DirectXMath.h'
$sharedIncludes += Join-Path $gr 'include/gr/jobs/JobGroup.h'
$sharedIncludes += Join-Path $gr 'include/gr/jobs/JobSystem.h'
$env:INCLUDE = "$vc/include;$kit/Include/$sdk/ucrt;$kit/Include/$sdk/shared;$kit/Include/$sdk/um"
$env:LIB = "$vc/lib/x64;$kit/Lib/$sdk/ucrt/x64;$kit/Lib/$sdk/um/x64"
$cl = "$vc/bin/HostX64/x64/cl.exe"
$out = New-Item -ItemType Directory -Path $OutputDirectory
$scratch = New-Item -ItemType Directory -Path (Join-Path $out.FullName 'scratch')
$env:TEMP = $scratch.FullName
$env:TMP = $scratch.FullName
$cpuBudget = 24MB
$reserve = 100GB
$volumes = @('C:\', 'D:\', [IO.Path]::GetPathRoot($out.FullName)) | Select-Object -Unique

function Confirm-ProcessBudget([string]$Stage, [long]$ForecastBytes) {
    $measurement = Get-ChildItem -LiteralPath $out.FullName -Recurse -File -Force | Measure-Object -Property Length -Sum
    $retained = [long]$measurement.Sum
    $free = [ordered]@{}
    foreach ($volume in $volumes) {
        $free[$volume] = [IO.DriveInfo]::new($volume).AvailableFreeSpace
    }
    $storage = [ordered]@{
        Stage = $Stage
        At = (Get-Date -Format o)
        OutputAndScratchBytes = $retained
        ForecastBytes = $ForecastBytes
        BudgetBytes = $cpuBudget
        FreeBytes = $free
    }
    "STORAGE $($storage | ConvertTo-Json -Compress)"
    if ($retained + $ForecastBytes -gt $cpuBudget -or
        @($free.Values | Where-Object { $_ -lt ($reserve + $ForecastBytes) }).Count) {
        throw "Недостаточно места для этапа fixture: $Stage."
    }
    if ($env:OGSR_BH_BUDGET_GUARD) {
        & $env:OGSR_BH_BUDGET_GUARD -Phase "cpu/$Stage" -ProjectedBytes $ForecastBytes
    }
}

$expected = $null
foreach ($variant in $variants.GetEnumerator()) {
    $directory = New-Item -ItemType Directory -Path (Join-Path $out.FullName $variant.Key)
    $scene = $variant.Value.Scene
    $types = $variant.Value.Types
    "SOURCE $($variant.Key) GameDx12StaticScene.cpp $($scene.Blob) $($scene.Sha256)"
    "SOURCE $($variant.Key) GameDx12StaticScene.h $($types.Blob) $($types.Sha256)"
    $generated = [ordered]@{}
    $snippets = Extract-Variant $scene.Text $types.Text
    foreach ($item in $snippets.GetEnumerator()) {
        $path = Join-Path $directory.FullName $item.Key
        $bytes = [Text.Encoding]::UTF8.GetBytes($item.Value)
        $generated[$path] = Get-Sha256 $bytes
        [IO.File]::WriteAllBytes($path, $bytes)
        if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -cne $generated[$path]) {
            throw "Байты извлечённого production-фрагмента не совпали: $path."
        }
        "SNIPPET $($variant.Key) $($item.Key) $($generated[$path])"
    }
    $flags = @('/nologo','/EHsc','/std:c++20','/utf-8','/MT','/O2','/DNOMINMAX',
        '/DOGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE', "/I$engine", "/I$math", "/I$gr/include", "/I$dx", "/I$($directory.FullName)")
    if ($dynamicGate) { $flags += '/fp:fast' }
    if ($variant.Value.Define) { $flags += $variant.Value.Define }
    Confirm-ProcessBudget "$($variant.Key)/cl" 8MB
    Push-Location -LiteralPath $directory.FullName
    try {
        & $cl @flags /showIncludes $fixture /Fe:object-draw-packets.exe /link $jobs *> build.log
        $exitCode = $LASTEXITCODE
        if ($exitCode -ne 0) {
            Get-Content -LiteralPath build.log -Tail 35 | Out-Host
            throw "MSVC: $($variant.Key), код $exitCode"
        }
        $includeTrace = [IO.File]::ReadAllText((Join-Path $directory.FullName 'build.log')).Replace('/', '\')
        foreach ($path in $sharedIncludes + $variant.Value.Includes + @($generated.Keys)) {
            $physical = (Resolve-Path -LiteralPath $path).Path
            if (!$includeTrace.Contains($physical, [StringComparison]::OrdinalIgnoreCase)) {
                throw "MSVC не подтвердил физический include $physical."
            }
        }
        foreach ($path in $helperPaths) {
            if ($path -notin $variant.Value.Includes -and
                $includeTrace.Contains((Resolve-Path -LiteralPath $path).Path, [StringComparison]::OrdinalIgnoreCase)) {
                throw "Вариант $($variant.Key) использует посторонний resolver/packet header: $path."
            }
        }
        foreach ($path in $generated.Keys) {
            if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -cne $generated[$path]) {
                throw "Фрагмент production-исходника изменился во время компиляции: $path."
            }
        }
        foreach ($mode in 'serial','parallel','verify') {
            Confirm-ProcessBudget "$($variant.Key)/$mode" 128KB
            & ./object-draw-packets.exe $mode *> "$mode.log"
            $exitCode = $LASTEXITCODE
            $lines = @(Get-Content -LiteralPath "$mode.log")
            if ($exitCode -ne 0 -or $passMarker -cnotin $lines) {
                $lines | Out-Host
                throw "Прогон $($variant.Key)/$mode завершился с кодом $exitCode."
            }
            $packets = $lines -join "`n"
            if ($null -eq $expected) { $expected = $packets }
            if ($packets -cne $expected) { throw "Изменился порядок или состав пакетов $($variant.Key)/$mode." }
            "PASS $($variant.Key)/$mode"
        }
    } finally { Pop-Location }
}
Confirm-ProcessBudget 'complete' 0

foreach ($path in $sourceHashes.Keys) {
    if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -cne $sourceHashes[$path]) {
        throw "Входной файл fixture изменился во время прогона: $path."
    }
}
