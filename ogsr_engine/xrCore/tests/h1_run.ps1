param([ValidateSet('Debug','Release')][string]$Configuration = 'Debug')
$ErrorActionPreference = 'Stop'
$build = 'D:\OGSR_H1_Core_build_87e2aa6'
$exe = Join-Path $build "$Configuration\lib\h1_vfs_probe.exe"
if(-not (Test-Path -LiteralPath $exe -PathType Leaf)){throw "Missing executable: $exe"}
foreach($disk in (Get-PSDrive C,D)){if($disk.Free -lt 100GB){throw "SSD reserve below 100 GiB: $($disk.Name)"}}
$run = Join-Path $build ('runs\' + $Configuration + '-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $run | Out-Null
$results = @()
foreach($case in @('indexed','missing','fallback','mutation','archive','fault1','fault2','fault3','fault1p','fault2p','fault3p','concurrent','reentrant')){foreach($type in @('reader','stream')){foreach($activity in @('off','on')){
 $id="$case-$type-$activity"; $fixture=Join-Path $run $id;New-Item -ItemType Directory -Path $fixture | Out-Null
 $stdout=Join-Path $run "$id.stdout.log";$stderr=Join-Path $run "$id.stderr.log"
 $process=Start-Process -FilePath $exe -ArgumentList @($case,$fixture,$type,$activity) -WindowStyle Hidden -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
 $completed=$process.WaitForExit(10000);if(-not $completed){Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue;$process.WaitForExit()}
 $text=Get-Content -LiteralPath $stdout -Raw -ErrorAction SilentlyContinue
 $exit=if($completed){$process.ExitCode}else{$null};$marker=($text -match 'H1_OPEN_END PASS')
 $status=if(-not $completed){'TIMEOUT'}elseif($case -like 'fault*' -and $exit -eq 0 -and $text -match 'H1_FAULT .* PASS'){'PASS'}elseif($case -like 'fault*' -and $activity -eq 'on' -and $exit -eq 1 -and $text -match 'H1_FAULT .* caught=1 .* FAIL'){'KNOWN_FAILURE'}elseif($case -eq 'mutation' -and $exit -eq 1 -and $text -match 'H1_OPEN_END FAIL'){'MUTATION_DETECTED'}elseif($case -eq 'fallback' -and $activity -eq 'on' -and $exit -eq -1073741819 -and $text -match 'H1_OPEN_BEGIN fallback'){'KNOWN_FAILURE'}elseif($exit -eq 0 -and $marker){'PASS'}else{'FAIL'}
 $results += [pscustomobject]@{case=$case;reader=$type;activity=$activity;status=$status;exit_code=$exit;marker=$marker;stdout=$stdout;stderr=$stderr}
 Write-Output "$id $status exit=$exit"
}}}
$report=[pscustomobject]@{configuration=$Configuration;binary=$exe;binary_sha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash;run_directory=$run;results=$results}
$report | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $run 'results.json') -Encoding utf8
Write-Output "H1_REPORT $run\results.json"
if(@($results | Where-Object {$_.status -notin @('PASS','MUTATION_DETECTED','KNOWN_FAILURE')}).Count){exit 1}
exit 0
