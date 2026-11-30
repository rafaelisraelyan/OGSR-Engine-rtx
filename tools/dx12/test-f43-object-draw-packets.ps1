[CmdletBinding(DefaultParameterSetName = 'Run')]
param(
    [Parameter(Mandatory, ParameterSetName = 'Run')][string]$OutputDirectory,
    [Parameter(Mandatory, ParameterSetName = 'Run')][string]$JobLibrary,
    [Parameter(Mandatory, ParameterSetName = 'Provenance')][switch]$ProvenanceOnly,
    [string]$IntermediateSource,
    [ValidateSet('ObjectPackets', 'DynamicShadowView', 'StaticShadowView', 'SceneGeometry', 'GeometryColor')][string]$Gate = 'ObjectPackets',
    [ValidatePattern('^[0-9a-fA-F]{40}$')][string]$SceneBaseline,
    [ValidatePattern('^[0-9a-fA-F]{40}$')][string]$ColorBaseline,
    [ValidatePattern('^[0-9a-fA-F]{40}$')][string]$CandidateCommit
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
$dynamicGate = $Gate -eq 'DynamicShadowView'
$staticGate = $Gate -eq 'StaticShadowView'
$sceneGate = $Gate -eq 'SceneGeometry'
$colorGate = $Gate -eq 'GeometryColor'
$geometryGate = $sceneGate -or $colorGate
$shadowGate = $dynamicGate -or $staticGate
$arch4b = 'b756848dd3b6e3961751d7729f05ad9a65e11efc'
$arch4c = '0c9583983e4602d4f6828bf1b37926a36a44cb0a'
$arch4d = 'e494e42be69f30b58df93e47d37cae12aad4e82e'
$arch1d = 'f8fad3c9ced04fc37e940993b14fa991f491d6bf'
$baseline = if ($colorGate) { $ColorBaseline } elseif ($sceneGate) { $SceneBaseline } elseif ($staticGate) { $arch4c } elseif ($dynamicGate) { $arch4b }
    else { 'a1a229dddaa78817fbdce5765cebbfd8b07bb062' }
if ($sceneGate -and !$SceneBaseline) { throw 'SceneGeometry требует -SceneBaseline с полным SHA родительского checkpoint.' }
if (!$sceneGate -and $SceneBaseline) { throw '-SceneBaseline применяется только для SceneGeometry.' }
if ($colorGate -and !$ColorBaseline) { throw 'GeometryColor требует -ColorBaseline с полным SHA родительского checkpoint.' }
if (!$colorGate -and $ColorBaseline) { throw '-ColorBaseline применяется только для GeometryColor.' }
if (!$geometryGate -and $CandidateCommit) { throw '-CandidateCommit применяется только для SceneGeometry и GeometryColor.' }
if ($Gate -eq 'ObjectPackets' -and !$IntermediateSource) { throw 'ObjectPackets требует -IntermediateSource для ARCH-1c.' }
if ($Gate -ne 'ObjectPackets' -and $IntermediateSource) { throw "$Gate использует Git baseline без -IntermediateSource." }
$git = (Get-Command git -CommandType Application | Select-Object -First 1).Source
$engine = Join-Path $root 'ogsr_engine/xr_3da'
$lf = [string][char]10

function Get-BlobId([string]$Name, [string]$Snapshot = $baseline) {
    $id = & $git -C $root rev-parse --verify --end-of-options "${Snapshot}:ogsr_engine/xr_3da/$Name"
    if ($LASTEXITCODE -ne 0 -or $id -cnotmatch '^[0-9a-f]{40}$') { throw "Не найден baseline blob для $Name." }
    $id
}

function Get-Sha256([byte[]]$Bytes) {
    $algorithm = [Security.Cryptography.SHA256]::Create()
    try { [Convert]::ToHexString($algorithm.ComputeHash($Bytes)) }
    finally { $algorithm.Dispose() }
}

function Read-Blob([string]$Name, [string]$Snapshot = $baseline) {
    $id = Get-BlobId $Name $Snapshot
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
            Bytes = $content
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
    $preparationStart = '    const bool validExtras = extras.session'
    $candidateStart = '    const auto sceneGeometry = gameaux12::BorrowSceneGeometry(extras,'
    if ($geometryGate -and $Scene.Contains($candidateStart, [StringComparison]::Ordinal)) {
        $preparationStart = $candidateStart
    }
    $color = if ($colorGate) {
        Extract $Scene (Get-ColorStart $Scene) '    recording.StampOpaqueEnd();'
    } elseif ($sceneGate) { Extract $Scene $objectLoop '    recording.StampOpaqueEnd();' } else {
        (Extract $Scene $objectLoop '        for (const auto& group : extras.details)') + '    }' + $lf
    }
    $snippets = [ordered]@{
        'packet-types.inc' = Extract $Types $firstPacket '    struct Buffer12'
        'packet-culling.inc' = Extract $Scene 'bool SphereInside(' 'struct LocalShadowViews'
        'packet-clear.inc' = Extract $Scene 'void GameDx12StaticScene12::FramePreparation::Clear()' 'GameDx12StaticScene12::SunFrame GameDx12StaticScene12::CaptureSunFrame'
        'packet-preparation.inc' = Extract $Scene $preparationStart '    stats.cull_ms = Ms(cullStart);' -IncludeEnd
        'packet-deferred.inc' = Extract $Scene '    struct DeferredDraw' '    ID3D12PipelineState* boundPipeline'
        'packet-color.inc' = $color
        'packet-gr.inc' = $ranges
    }
    if ($geometryGate) {
        $snippets['packet-pose-upload.inc'] = Extract $Scene '    uint8_t* transformDestination = nullptr;' '    const float threshold = ps_r_alphatest_threshold;'
    }
    if ($colorGate) {
        $snippets['packet-color-callbacks.inc'] = Extract $Scene '    const auto drawStatic = [&](' (Get-ColorStart $Scene)
        $snippets['packet-deferred-sort.inc'] = Extract $Scene '    gameaux12::SortDeferredDraws(deferred,' '    const auto beginWater = [&]()'
    }
    $snippets
}

function Get-ColorStart([string]$Scene) {
    $anchor = '    const gameaux12::ColorGeometryVisibility colorVisibility'
    if ($Scene.Contains($anchor, [StringComparison]::Ordinal)) { return $anchor }
    '    // Базовое покрытие static:'
}

# Заголовки исторических режимов извлекаются из того же checkpoint, что и тела.
$sourceHashes = [ordered]@{}
$sharedIncludes = @()
$sharedHeaders = @('GameDx12AuxGeometry.h', 'GameDx12AnimatedBounds.h', 'GameDx12Surface.h',
    'GameDx12DeferredPass.h', 'GameDx12ShadowCullMask.h', 'GameDx12J2APreparation.h')
$objectHeaders = @('GameDx12ObjectGeometry.h', 'GameDx12ObjectDrawPackets.h')
$viewHeader = 'GameDx12ShadowViewPreparation.h'
$sceneHeader = 'GameDx12SceneGeometryView.h'
$colorHeader = 'GameDx12ColorGeometry.h'
$allLocalHeaders = $sharedHeaders + $objectHeaders + @($viewHeader, $sceneHeader, $colorHeader)
$ranges = Extract (Read-Blob 'GameDx12J2APreparation.cpp').Text 'bool GameDx12GR_RunRanges(' 'void GameDx12J2A_Shutdown()'
$baseScene = Read-Blob 'GameDx12StaticScene.cpp'
$baseTypes = Read-Blob 'GameDx12StaticScene.h'
$viewDefines = @('/DOGSR_OBJECT_PACKET_MODULE', '/DOGSR_DYNAMIC_SHADOW_VIEW_MODULE')
$sceneDefines = $viewDefines + '/DOGSR_SCENE_GEOMETRY_GATE'

if ($colorGate) {
    $commonHeaders = $sharedHeaders + $objectHeaders + @($viewHeader, $sceneHeader)
    $candidateHeaders = $commonHeaders + $colorHeader
    if ($CandidateCommit) {
        $candidateScene = Read-Blob 'GameDx12StaticScene.cpp' $CandidateCommit
        $candidateTypes = Read-Blob 'GameDx12StaticScene.h' $CandidateCommit
        foreach ($name in $commonHeaders + 'GameDx12J2APreparation.cpp') {
            if ((Get-BlobId $name $CandidateCommit) -cne (Get-BlobId $name)) {
                throw "GeometryColor обнаружил изменение общей зависимости между checkpoints: $name."
            }
        }
    } else {
        $scenePath = Join-Path $engine 'GameDx12StaticScene.cpp'
        $typesPath = Join-Path $engine 'GameDx12StaticScene.h'
        $candidateScene = Read-WorkingSource $scenePath
        $candidateTypes = Read-WorkingSource $typesPath
        $sourceHashes[$scenePath] = $candidateScene.Sha256
        $sourceHashes[$typesPath] = $candidateTypes.Sha256
        foreach ($name in $candidateHeaders + 'GameDx12J2APreparation.cpp') {
            $path = Join-Path $engine $name
            $source = Read-WorkingSource $path
            if ($name -ne $colorHeader -and $source.Blob -cne (Get-BlobId $name)) {
                throw "GeometryColor обнаружил изменение общей зависимости baseline: $path."
            }
            $sourceHashes[$path] = $source.Sha256
            "SOURCE shared $name $($source.Blob) $($source.Sha256)"
        }
    }
    if ((Get-ColorStart $baseScene.Text).Contains('ColorGeometryVisibility', [StringComparison]::Ordinal) -or
        !(Get-ColorStart $candidateScene.Text).Contains('ColorGeometryVisibility', [StringComparison]::Ordinal)) {
        throw 'GeometryColor требует старый production color loop в baseline и новый color module в candidate.'
    }
    $recordStart = '    const auto bindPipeline = [&]('
    $recordEnd = '    // Слоты декодируются на потоке владельца.'
    $baselineRecording = Extract $baseScene.Text $recordStart $recordEnd
    if ((Extract $candidateScene.Text $recordStart $recordEnd) -cne $baselineRecording) {
        throw 'GeometryColor изменил production PSO/binding или GPU submit bodies.'
    }
    $drawStart = '    const auto drawStatic = [&]('
    $baselineCallbacks = Extract $baseScene.Text $drawStart (Get-ColorStart $baseScene.Text)
    if ((Extract $candidateScene.Text $drawStart (Get-ColorStart $candidateScene.Text)) -cne $baselineCallbacks) {
        throw 'GeometryColor изменил draw call callbacks.'
    }
    "SOURCE accepted GPU binding $(Get-Sha256 ([Text.Encoding]::UTF8.GetBytes($baselineRecording)))"
    "SOURCE accepted draw callbacks $(Get-Sha256 ([Text.Encoding]::UTF8.GetBytes($baselineCallbacks)))"
    $defines = $sceneDefines + @('/DOGSR_SCENE_GEOMETRY_MODULE', '/DOGSR_COLOR_GEOMETRY_GATE')
    $variants = [ordered]@{
        baseline = @{Define=$defines; Scene=$baseScene; Types=$baseTypes}
        candidate = @{Define=($defines + '/DOGSR_COLOR_GEOMETRY_MODULE'); Scene=$candidateScene; Types=$candidateTypes}
    }
    if ($CandidateCommit) {
        $variants.baseline.Snapshot = $baseline
        $variants.baseline.Headers = $objectHeaders + @($viewHeader, $sceneHeader)
        $variants.candidate.Snapshot = $CandidateCommit
        $variants.candidate.Headers = $variants.baseline.Headers + $colorHeader
    } else {
        $variants.baseline.Includes = @($commonHeaders | ForEach-Object { Join-Path $engine $_ })
        $variants.candidate.Includes = @($candidateHeaders | ForEach-Object { Join-Path $engine $_ })
    }
    $passMarker = 'PASS native geometry color parity'
} elseif ($shadowGate) {
    $checkpoint = if ($staticGate) { $arch4d } else { $arch4c }
    $candidateScene = Read-Blob 'GameDx12StaticScene.cpp' $checkpoint
    $candidateTypes = Read-Blob 'GameDx12StaticScene.h' $checkpoint
    $verifyStart = '            if (grMode == renderprep12::Mode::Verify)'
    $verifyEnd = '                stats.grMode = "static-verify";'
    $legacyStart = '        if (part != ShadowDrawPart::Dynamic)'
    $legacyEnd = '        if (projection < sunDetails.size()'
    $legacyStaticStart = '    const auto visitLegacyCasters = '
    $legacyStaticEnd = '    auto& prepared = m_preparedFrame;'
    foreach ($markers in @(@($verifyStart, $verifyEnd), @($legacyStart, $legacyEnd),
                          @($legacyStaticStart, $legacyStaticEnd))) {
        $reference = Extract $baseScene.Text $markers[0] $markers[1]
        if ((Extract $candidateScene.Text $markers[0] $markers[1]) -cne $reference) {
            throw "$Gate изменил независимый путь: $($markers[0])."
        }
        "SOURCE independent $($markers[0].Trim()) $(Get-Sha256 ([Text.Encoding]::UTF8.GetBytes($reference)))"
    }
    if ($staticGate) {
        $defines = $viewDefines + '/DOGSR_STATIC_SHADOW_GATE'
        $headers = $objectHeaders + $viewHeader
        $variants = [ordered]@{
            baseline = @{Define=$defines; Scene=$baseScene; Types=$baseTypes; Snapshot=$baseline; Headers=$headers}
            candidate = @{Define=$defines; Scene=$candidateScene; Types=$candidateTypes; Snapshot=$checkpoint; Headers=$headers}
        }
        $passMarker = 'PASS native static shadow view parity'
    } else {
        $defines = @('/DOGSR_OBJECT_PACKET_MODULE', '/DOGSR_DYNAMIC_SHADOW_GATE')
        $variants = [ordered]@{
            baseline = @{Define=$defines; Scene=$baseScene; Types=$baseTypes; Snapshot=$baseline; Headers=$objectHeaders}
            candidate = @{Define=($viewDefines + '/DOGSR_DYNAMIC_SHADOW_GATE'); Scene=$candidateScene;
                Types=$candidateTypes; Snapshot=$checkpoint; Headers=($objectHeaders + $viewHeader)}
        }
        $passMarker = 'PASS native dynamic shadow view parity'
    }
} elseif ($sceneGate) {
    $checkpoint = if ($CandidateCommit) { $CandidateCommit } else { $arch1d }
    $candidateScene = Read-Blob 'GameDx12StaticScene.cpp' $checkpoint
    $candidateTypes = Read-Blob 'GameDx12StaticScene.h' $checkpoint
    $anchor = '    const auto sceneGeometry = gameaux12::BorrowSceneGeometry(extras,'
    if ($baseScene.Text.Contains($anchor, [StringComparison]::Ordinal) -or
        !$candidateScene.Text.Contains($anchor, [StringComparison]::Ordinal)) {
        throw 'SceneGeometry требует исходный geometry contract в baseline и BorrowSceneGeometry в candidate.'
    }
    $headers = $objectHeaders + $viewHeader
    $variants = [ordered]@{
        baseline = @{Define=$sceneDefines; Scene=$baseScene; Types=$baseTypes; Snapshot=$baseline; Headers=$headers}
        candidate = @{Define=($sceneDefines + '/DOGSR_SCENE_GEOMETRY_MODULE'); Scene=$candidateScene;
            Types=$candidateTypes; Snapshot=$checkpoint; Headers=($headers + $sceneHeader)}
    }
    $passMarker = 'PASS native scene geometry parity'
} else {
    $intermediate = (Resolve-Path -LiteralPath $IntermediateSource).Path
    $intermediateInput = Read-WorkingSource $intermediate
    $sourceHashes[$intermediate] = $intermediateInput.Sha256
    $variants = [ordered]@{
        baseline = @{Define=$null; Scene=$baseScene; Types=$baseTypes; Snapshot=$baseline; Headers=@()}
        intermediate = @{Define='/DOGSR_OBJECT_GEOMETRY_MODULE'; Scene=$intermediateInput;
            Types=$baseTypes; Snapshot=$arch4b; Headers=@('GameDx12ObjectGeometry.h')}
        candidate = @{Define='/DOGSR_OBJECT_PACKET_MODULE'; Scene=(Read-Blob 'GameDx12StaticScene.cpp' $arch4b);
            Types=(Read-Blob 'GameDx12StaticScene.h' $arch4b); Snapshot=$arch4b; Headers=$objectHeaders}
    }
    $passMarker = 'PASS native object color and shadow packet parity'
}

function Get-VariantSourcePlan($Variant) {
    $files = [ordered]@{}
    if ($Variant.Snapshot) {
        foreach ($name in $sharedHeaders + $Variant.Headers) {
            $archive = Read-Blob $name $Variant.Snapshot
            $files[$name] = @{Kind='header'; Bytes=$archive.Bytes; Sha256=$archive.Sha256; Blob=$archive.Blob}
        }
    }
    foreach ($snippet in (Extract-Variant $Variant.Scene.Text $Variant.Types.Text).GetEnumerator()) {
        $bytes = [Text.Encoding]::UTF8.GetBytes($snippet.Value)
        $files[$snippet.Key] = @{Kind='fragment'; Bytes=$bytes; Sha256=(Get-Sha256 $bytes)}
    }
    $files
}

$fixture = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot 'test-f43-object-draw-packets.cpp')).Path
$sourcePlans = [ordered]@{}
foreach ($variant in $variants.GetEnumerator()) {
    $sourcePlans[$variant.Key] = Get-VariantSourcePlan $variant.Value
}

if ($ProvenanceOnly) {
    $report = [ordered]@{
        Gate=$Gate; Baseline=$baseline; Fixture=(Get-FileHash -LiteralPath $fixture -Algorithm SHA256).Hash
        Runner=(Get-FileHash -LiteralPath $PSCommandPath -Algorithm SHA256).Hash
        LocalSourceSHA256=$sourceHashes
        Compile='NOT_RUN'; CPU='NOT_RUN'; GPU='NOT_RUN'; Variants=[ordered]@{}
    }
    foreach ($variant in $variants.GetEnumerator()) {
        $files = [ordered]@{}
        foreach ($file in $sourcePlans[$variant.Key].GetEnumerator()) {
            $files[$file.Key] = [ordered]@{Kind=$file.Value.Kind; SHA256=$file.Value.Sha256; Blob=$file.Value.Blob}
        }
        $report.Variants[$variant.Key] = [ordered]@{
            IncludesFrom=$variant.Value.Snapshot
            SceneBlob=$variant.Value.Scene.Blob; SceneSHA256=$variant.Value.Scene.Sha256
            TypesBlob=$variant.Value.Types.Blob; TypesSHA256=$variant.Value.Types.Sha256
            Files=$files
        }
    }
    foreach ($path in $sourceHashes.Keys) {
        if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -cne $sourceHashes[$path]) {
            throw "Вход изменился при построении source plan: $path."
        }
    }
    $report | ConvertTo-Json -Depth 8 -Compress
    "PASS source provenance $Gate"
    return
}

$jobs = (Resolve-Path -LiteralPath $JobLibrary).Path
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

$expected = @{}
$expectedPositive = $null
foreach ($variant in $variants.GetEnumerator()) {
    $directory = New-Item -ItemType Directory -Path (Join-Path $out.FullName $variant.Key)
    $scene = $variant.Value.Scene
    $types = $variant.Value.Types
    "SOURCE $($variant.Key) GameDx12StaticScene.cpp $($scene.Blob) $($scene.Sha256)"
    "SOURCE $($variant.Key) GameDx12StaticScene.h $($types.Blob) $($types.Sha256)"
    $generated = [ordered]@{}
    foreach ($file in $sourcePlans[$variant.Key].GetEnumerator()) {
        $path = Join-Path $directory.FullName $file.Key
        [IO.File]::WriteAllBytes($path, $file.Value.Bytes)
        $generated[$path] = $file.Value.Sha256
        if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -cne $file.Value.Sha256) {
            throw "Байты production исходника не совпали: $path."
        }
        if ($file.Value.Kind -eq 'header') {
            "SOURCE $($variant.Key) $($file.Key) $($file.Value.Blob) $($file.Value.Sha256)"
        } else {
            "SNIPPET $($variant.Key) $($file.Key) $($file.Value.Sha256)"
        }
    }
    $flags = @('/nologo','/EHsc','/std:c++20','/utf-8','/MT','/O2','/DNOMINMAX',
        '/DOGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE', "/I$($directory.FullName)", "/I$engine", "/I$math", "/I$gr/include", "/I$dx")
    if ($shadowGate -or $geometryGate) { $flags += '/fp:fast' }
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
        $acceptedIncludes = @($variant.Value.Includes | Where-Object { $_ })
        foreach ($path in $sharedIncludes + $acceptedIncludes + @($generated.Keys)) {
            $physical = (Resolve-Path -LiteralPath $path).Path
            if (!$includeTrace.Contains($physical, [StringComparison]::OrdinalIgnoreCase)) {
                throw "MSVC не подтвердил физический include $physical."
            }
        }
        foreach ($name in $allLocalHeaders) {
            $path = Join-Path $engine $name
            if ($path -notin $acceptedIncludes -and $includeTrace.Contains($path, [StringComparison]::OrdinalIgnoreCase)) {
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
            $key = if ($staticGate) { $mode } else { 'any' }
            if (!$expected.ContainsKey($key)) { $expected[$key] = $packets }
            if ($packets -cne $expected[$key]) { throw "Изменился порядок или состав пакетов $($variant.Key)/$mode." }
            if ($staticGate) {
                $positive = ($lines | Where-Object { !$_.StartsWith('static rejected ', [StringComparison]::Ordinal) }) -join "`n"
                if ($null -eq $expectedPositive) { $expectedPositive = $positive }
                if ($positive -cne $expectedPositive) { throw "Изменились принятые пакеты $($variant.Key)/$mode." }
            }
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
