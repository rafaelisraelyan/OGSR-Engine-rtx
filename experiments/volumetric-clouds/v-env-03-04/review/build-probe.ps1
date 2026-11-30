param([Parameter(Mandatory)][ValidatePattern('^[a-z0-9_-]+$')][string] $Run)
$ErrorActionPreference = 'Stop'
$payload = Split-Path $PSScriptRoot
$source = Join-Path $payload 'source'
$build = Join-Path $payload "build/$Run"
$logs = Join-Path $PSScriptRoot "runs/$Run"
if ((Test-Path -LiteralPath $build)) {
    throw 'Build and run paths must be unused'
}
$shaders = Join-Path $build 'shaders'
[IO.Directory]::CreateDirectory($shaders) | Out-Null
[IO.Directory]::CreateDirectory($logs) | Out-Null
$msvc = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207'
$kit = 'C:\Program Files (x86)\Windows Kits\10'
$sdk = '10.0.26100.0'
$cl = Join-Path $msvc 'bin/Hostx64/x64/cl.exe'
$fxc = Join-Path $kit "bin/$sdk/x64/fxc.exe"
$dxc = Join-Path $kit "bin/$sdk/x64/dxc.exe"
$include = @( (Join-Path $msvc 'include') )
$include += 'ucrt','shared','um','winrt','cppwinrt' | ForEach-Object { Join-Path $kit "Include/$sdk/$_" }
$libs = @( (Join-Path $msvc 'lib/x64') )
$libs += 'ucrt','um' | ForEach-Object { Join-Path $kit "Lib/$sdk/$_/x64" }
$flags = @('/nologo','/std:c++20','/O2','/Ob2','/DNDEBUG','/MD','/EHsc','/W4','/permissive-','/utf-8','/Zc:__cplusplus')
$flags += '/I' + (Join-Path $source 'src')
$flags += $include | ForEach-Object { '/I' + $_ }
$link = @('/link','/INCREMENTAL:NO','/MACHINE:X64')
$link += $libs | ForEach-Object { '/LIBPATH:' + $_ }
$static = 'd3d12.lib','dxgi.lib','dxguid.lib','d3dcompiler.lib','user32.lib','bcrypt.lib'
$files = 'AtmosphereTransportProbe.cpp','AtmosphereReference.cpp','Renderer.cpp','Window.cpp','Common.cpp','CloudFaultInjection.cpp'
$inputs = $files | ForEach-Object { Join-Path $source "src/$_" }
$exe = Join-Path $build 'OGSRAtmosphereTransportProbe.exe'
$events = Join-Path $logs 'exit-codes.log'
& $cl @flags /DWIN32_LEAN_AND_MEAN /DNOMINMAX /DUNICODE /D_UNICODE ('/Fo'+$build+'\') ('/Fe'+$exe) @inputs @link @static *> (Join-Path $logs 'msvc.log')
$status = $LASTEXITCODE
"MSVC=$status" | Add-Content -LiteralPath $events
if ($status) { exit $status }
$test = Join-Path $build 'OGSRAtmosphereTransportTests.exe'
& $cl @flags ('/I'+(Join-Path $source 'src')) ('/Fo'+$build+'\') ('/Fe'+$test) (Join-Path $source 'tests/atmosphere_transport_test.cpp') (Join-Path $source 'src/AtmosphereReference.cpp') @link *> (Join-Path $logs 'msvc-cpu.log')
$status = $LASTEXITCODE
"MSVC/CPU=$status" | Add-Content -LiteralPath $events
if ($status) { exit $status }
$hlsl = 'AtmosphereProbe.hlsl','AtmosphereLutProbe.hlsl','AtmosphereTransport.hlsl','AtmosphereTransportSky.hlsl','AtmosphereTransportAP.hlsl'
$hlsl += 'CelestialSky.hlsl'
foreach ($shader in $hlsl) { Copy-Item -LiteralPath (Join-Path $source "shaders/$shader") -Destination $shaders }
$entries = [ordered]@{ BakeTransmittance='AtmosphereLutProbe.hlsl'; BakeMultiple='AtmosphereTransport.hlsl'
    BakeSky='AtmosphereTransportSky.hlsl'; DirectSky='AtmosphereTransportSky.hlsl'; LookupSky='AtmosphereTransportSky.hlsl'
    TwilightAp='AtmosphereTransportAP.hlsl'; BakeAp='AtmosphereTransportAP.hlsl'; DirectAp='AtmosphereTransportAP.hlsl'; LookupAp='AtmosphereTransportAP.hlsl'; ComposeAp='AtmosphereTransportAP.hlsl'
    LookupCelestialSky='CelestialSky.hlsl'; DrawSolarDisk='CelestialSky.hlsl'; ComposeCelestialSky='CelestialSky.hlsl'
    DrawLunarDisk='CelestialSky.hlsl'; LunarPortrait='CelestialSky.hlsl'; DrawStars='CelestialSky.hlsl' }
foreach ($entry in $entries.GetEnumerator()) {
    $file = Join-Path $shaders $entry.Value
    & $fxc /nologo /T cs_5_1 /E $entry.Key /Fo (Join-Path $build "$($entry.Key).dxbc") $file *> (Join-Path $logs "fxc-$($entry.Key).log")
    $status = $LASTEXITCODE
    "FXC/$($entry.Key)=$status" | Add-Content -LiteralPath $events
    if ($status) { exit $status }
    & $dxc -T cs_6_0 -E $entry.Key -Fo (Join-Path $build "$($entry.Key).dxil") $file *> (Join-Path $logs "dxc-$($entry.Key).log")
    $status = $LASTEXITCODE
    "DXC/$($entry.Key)=$status" | Add-Content -LiteralPath $events
    if ($status) { exit $status }
}
Get-FileHash -LiteralPath (@($exe) + ($hlsl | ForEach-Object { Join-Path $shaders $_ })) |
    ConvertTo-Json | Set-Content -LiteralPath (Join-Path $logs 'build-hashes.json') -Encoding utf8
exit 0

