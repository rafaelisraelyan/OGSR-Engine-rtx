param([ValidateSet('Debug','Release')][string]$Configuration='Debug')
$ErrorActionPreference='Stop'
$root='D:\OGSR_H1_Core_87e2aa6';$build='D:\OGSR_H1_Core_build_87e2aa6'
$env:TEMP=Join-Path $build 'temp';$env:TMP=$env:TEMP
$logDirectory=Join-Path $build ('build-logs\'+$Configuration+'-'+[Guid]::NewGuid().ToString('N'));New-Item -ItemType Directory -Path $logDirectory | Out-Null
$ms='C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\MSBuild.exe'
$projects=@('3rd_party\Src\lzo\lzo.vcxproj','3rd_party\Src\mimalloc\mimalloc-lib.vcxproj','3rd_party\Src\lz4\liblz4.vcxproj','3rd_party\Src\zstd\libzstd.vcxproj','3rd_party\Src\libsquashfs\libsquashfs.vcxproj','ogsr_engine\xrCore\xrCore.vcxproj','ogsr_engine\xrCore\tests\h1_vfs_probe.vcxproj')
foreach($project in $projects){
 foreach($disk in (Get-PSDrive C,D)){if($disk.Free -lt 100GB){throw "Reserve violated on $($disk.Name)"}}
 $size=0;foreach($dir in @($root,$build)){Get-ChildItem -LiteralPath $dir -Recurse -File -Force | ForEach-Object {$size += $_.Length}};if($size -ge 34GB){throw 'H1 34 GiB cap reached'}
 $name=[IO.Path]::GetFileNameWithoutExtension($project);$int="$build\$Configuration\$name\";$out="$build\$Configuration\lib\"
 $args=@((Join-Path $root $project),'-nologo','-m:1','-verbosity:quiet',"-p:Configuration=$Configuration",'-p:Platform=x64',"-p:SolutionDir=$root\","-p:OutDir=$out","-p:IntDir=$int","-p:ForceImportAfterCppTargets=$root\ogsr_engine\xrCore\tests\h1-isolated-output.targets",'-p:BuildProjectReferences=false','-p:OGSR_H1_VFS_TEST=true',"-fileLoggerParameters:LogFile=$logDirectory\build-$Configuration-$name.log;Verbosity=normal")
 & $ms @args;if($LASTEXITCODE -ne 0){throw "Build failed $Configuration $name"}
 Write-Output "H1_BUILD_PASS $Configuration $name bytes_before=$size"
}
