param(
    [Parameter(Mandatory)][string]$RuntimeRoot,
    [ValidatePattern('^r[0-9]+$')][string]$Version = 'r5',
    [string]$Fxc = 'fxc.exe',
    [switch]$FromSource
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$base = (Resolve-Path -LiteralPath $RuntimeRoot).ProviderPath
$build = Join-Path $base "V-DENOISE-02/build/$Version"
if (Test-Path -LiteralPath $build) { throw 'Для сборки требуется новый номер' }
node (Join-Path $PSScriptRoot 'Verify-Source.cjs')
if ($LASTEXITCODE -ne 0) { throw 'Проверка исходников' }
$layout = Get-Content -Raw -LiteralPath (Join-Path $root 'source-layout.json') | ConvertFrom-Json -AsHashtable
$seedRuntime = Join-Path $base 'V-DENOISE-02/build/r4/runtime'
$cl = (Get-Command cl.exe -ErrorAction Stop).Source
$fxcPath = (Get-Command $Fxc -ErrorAction Stop).Source
$dependencies = @()
if ($FromSource) {
    $dependencies = @($layout.modules | ForEach-Object { Join-Path $root "source/modules/$_.cpp" })
} else {
    foreach ($object in Get-Content -Raw -LiteralPath (Join-Path $root 'evidence/02e-objects.json') | ConvertFrom-Json) {
        $file = Join-Path $base ('objects-02E/' + [IO.Path]::GetFileName($object.entry))
        if ((Get-FileHash -LiteralPath $file).Hash.ToLowerInvariant() -cne $object.sha256) { throw "Неверный OBJ $file" }
        $dependencies += $file
    }
}
if (!(Test-Path -LiteralPath $seedRuntime -PathType Container)) { throw 'Нужен восстановленный архивный runtime r4' }

New-Item -ItemType Directory -Path $build | Out-Null
$runtime = Join-Path $build 'runtime'
Copy-Item -LiteralPath $seedRuntime -Destination $runtime -Recurse
$temp = Join-Path $build 'temp'
$shaders = Join-Path $build 'shaders'
$logs = Join-Path $build 'logs'
foreach ($dir in $temp,$shaders,$logs) { New-Item -ItemType Directory -Path $dir | Out-Null }
foreach ($variant in 'foundation','denoise') {
    foreach ($item in $layout.variants[$variant].GetEnumerator()) {
        $dest = Join-Path $shaders "$variant/$($item.Key)"
        [void][IO.Directory]::CreateDirectory((Split-Path -Parent $dest))
        Copy-Item -LiteralPath (Join-Path $root $item.Value) -Destination $dest
    }
}
function Invoke-Job([string]$Name,[string]$Program,[string[]]$Arguments) {
    @{Name=$Name; Program=$Program; Arguments=$Arguments} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $logs "$Name.command.json")
    & $Program @Arguments 2>&1 | Out-File -LiteralPath (Join-Path $logs "$Name.log") -Encoding utf8
    if ($LASTEXITCODE -ne 0) { throw "$Name завершился с кодом $LASTEXITCODE" }
}

$priorTemp = $env:TEMP
$priorTmp = $env:TMP
Push-Location -LiteralPath $temp
try {
    $env:TEMP = $temp
    $env:TMP = $temp
    $includes = @(('/I'+(Join-Path $root 'source/host')), ('/I'+(Join-Path $root 'source/headers')))
    $flags = @('/nologo','/std:c++20','/O2','/Ob2','/DNDEBUG','/MD','/EHsc','/W4','/permissive-','/utf-8',
        '/DWIN32_LEAN_AND_MEAN','/DNOMINMAX','/DUNICODE','/D_UNICODE')
    $arguments = $flags + $includes + @(('/Fo'+$temp+'\'),('/Fe:'+(Join-Path $runtime 'OGSRAtmosphereTransportProbe-denoise.exe')),
        (Join-Path $root 'source/host/AtmosphereTransportProbe.cpp')) + $dependencies +
        @('/link','/INCREMENTAL:NO','/MACHINE:X64','d3d12.lib','dxgi.lib','dxguid.lib','d3dcompiler.lib','user32.lib','bcrypt.lib','gdi32.lib')
    Invoke-Job 'MSVC' $cl $arguments

    $denoise = Join-Path $shaders 'denoise'
    $foundation = Join-Path $shaders 'foundation'
    foreach ($view in 'panorama','perspective') {
        foreach ($entry in 'SharedAtmosphereCloud','SharedAtmosphereCloudTransition') {
            $stem = if ($view -eq 'perspective') { "$entry-v07" } else { $entry }
            $output = "RenderSharedCloud-$stem-diversity-denoise.dxbc"
            $argsFxc = @('/nologo','/T','cs_5_1','/E','RenderSharedCloud','/D','OGSR_DENOISE_TRACE=1',
                '/D','OGSR_CLOUD_FORM_Y_SCALE=1.0f','/I',$denoise,'/I',$foundation)
            if ($view -eq 'perspective') { $argsFxc += @('/D','OGSR_VIEW_FRONTEND=1','/D','OGSR_VIEW_PERSPECTIVE=1','/D','OGSR_GROUND_SHADOW=1') }
            Invoke-Job "$view-$entry" $fxcPath ($argsFxc + @('/Fo',(Join-Path $runtime $output),(Join-Path $denoise "$view/$entry.hlsl")))
        }
    }
    foreach ($shader in 'CloudResolve','DynamicCloudResolve') {
        foreach ($entry in 'ResolveTemporal','ResolveSpatial','ComposeResolved') {
            Invoke-Job "$shader-$entry" $fxcPath @('/nologo','/T','cs_5_1','/E',$entry,'/Fo',
                (Join-Path $runtime "$entry-$shader-denoise.dxbc"),(Join-Path $denoise "$shader.hlsl"))
        }
    }
} finally {
    Pop-Location
    $env:TEMP = $priorTemp
    $env:TMP = $priorTmp
}
Get-ChildItem -LiteralPath $runtime -File | Where-Object Extension -In '.exe','.dxbc','.bin' | Sort-Object Name | ForEach-Object {
    (Get-FileHash -LiteralPath $_.FullName).Hash.ToLowerInvariant() + '  ' + $_.Name
} | Set-Content -Encoding utf8 -LiteralPath (Join-Path $build 'products.sha256')
@{Version=$Version; SourceSnapshot=$root; RecompiledModules=[bool]$FromSource; InheritedRuntime=$seedRuntime} |
    ConvertTo-Json | Set-Content -LiteralPath (Join-Path $build 'manifest.json')
