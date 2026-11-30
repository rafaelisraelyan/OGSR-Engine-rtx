param([Parameter(Mandatory)][ValidatePattern('^[a-z0-9_-]+$')][string] $Run,
      [ValidatePattern('^[a-z0-9_-]+$')][string] $ReadFrom, [switch] $Lunar, [switch] $Stars, [switch] $All)
$ErrorActionPreference = 'Stop'
$payload = Split-Path $PSScriptRoot
$source = Join-Path $payload 'source'
$build = Join-Path $payload "build/$Run"
$logs = Join-Path $PSScriptRoot "runs/$Run"
if (!(Test-Path -LiteralPath $build)) {
    throw 'Compile the atmosphere probe configuration before its CPU tests'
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
$flags += $include | ForEach-Object { '/I' + $_ }
$link = @('/link','/INCREMENTAL:NO','/MACHINE:X64')
$link += $libs | ForEach-Object { '/LIBPATH:' + $_ }
$static = 'd3d12.lib','dxgi.lib','dxguid.lib','d3dcompiler.lib','user32.lib','bcrypt.lib'
$tests=@('celestial_contract_test','atmosphere_twilight_test')
if ($Lunar) { $tests=@('lunar_ephemeris_test') }
if ($Stars) { $tests=@('star_field_test') }
if ($All) { $tests+=@('lunar_ephemeris_test','star_field_test') }
$events=Join-Path $logs 'exit-codes.log'
foreach ($name in $tests) {
    $test=Join-Path $build "$name.exe"
    & $cl @flags ('/I'+(Join-Path $source 'src')) ('/Fo'+$build+'\') ('/Fe'+$test) (Join-Path $source "tests/$name.cpp") (Join-Path $source 'src/AtmosphereReference.cpp') @link *> (Join-Path $logs "$name-msvc.log")
    $status=$LASTEXITCODE
    "MSVC/$name=$status" | Add-Content -LiteralPath $events
    if ($status) { exit $status }
    $parameters=@()
    if ($name -eq 'atmosphere_twilight_test') {
        $raw = if ($ReadFrom) { Join-Path $PSScriptRoot "runs/$ReadFrom/raw" } else { Join-Path $logs 'raw' }
        $parameters=@((Join-Path $raw 'twilight-inputs.f32'), (Join-Path $raw 'twilight-rays.f32'))
    }
    & $test @parameters 1> (Join-Path $logs "$name.csv") 2> (Join-Path $logs "$name.log")
    $status = $LASTEXITCODE
    "CPU/$name=$status" | Add-Content -LiteralPath $events
    if ($status) { exit $status }
}
exit 0
