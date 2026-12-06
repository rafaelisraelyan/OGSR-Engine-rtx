[CmdletBinding()]
param([Parameter(Mandatory)][string]$OutputDirectory)
$Source=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
$Output=[IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $Output) { throw "Каталог результата уже существует $Output" }
$ErrorActionPreference='Stop'
New-Item -ItemType Directory -Path $Output | Out-Null
Set-Location -LiteralPath $Output
$vc='C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/VC/Tools/MSVC/14.44.35207'
$kit='C:/Program Files (x86)/Windows Kits/10'
$ver='10.0.26100.0'
$env:INCLUDE="$vc/include;$kit/Include/$ver/ucrt;$kit/Include/$ver/shared;$kit/Include/$ver/um;$kit/Include/$ver/winrt"
$env:LIB="$vc/lib/x64;$kit/Lib/$ver/ucrt/x64;$kit/Lib/$ver/um/x64"
$env:TEMP=$env:TMP=$Output
$engine="$Source/ogsr_engine/xr_3da"
& "$vc/bin/Hostx64/x64/cl.exe" /nologo /EHsc /std:c++20 /W4 /utf-8 /DOGSR_ENABLE_EXPERIMENTAL_DX12_GAME_BRIDGE "/I$engine" "$engine/GameDx12FrameComposition.cpp" "$PSScriptRoot/test-shared-hdr-display.cpp" /Fe:hdr-display.exe /link d3d12.lib dxgi.lib d3dcompiler.lib 2>&1 | Tee-Object -FilePath build.log
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& "$vc/bin/Hostx64/x64/cl.exe" /nologo /EHsc /std:c++20 /W4 /utf-8 "/I$engine" "$Source/tools/dx12/test-f43-pass-graph.cpp" /Fe:pass-graph.exe 2>&1 | Tee-Object -FilePath graph-build.log
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& ./pass-graph.exe 2>&1 | Tee-Object -FilePath graph.log
$fail=$LASTEXITCODE
foreach ($mode in @('warp','hardware')) {
    foreach ($validation in @('debug','gbv')) {
        & ./hdr-display.exe $mode $validation 2>&1 | Tee-Object -FilePath "$mode-$validation.log"
        if ($LASTEXITCODE -ne 0) { $fail=1 }
    }
}
exit $fail
