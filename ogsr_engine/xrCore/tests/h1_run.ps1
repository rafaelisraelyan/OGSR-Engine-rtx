param([ValidateSet('Debug','Release')][string]$Configuration = 'Debug',[int]$TimeoutSeconds = 10,[switch]$Strict)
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
 $psi = New-Object System.Diagnostics.ProcessStartInfo
 $psi.FileName = $exe
 $psi.Arguments = "$case `"$fixture`" $type $activity"
 $psi.RedirectStandardOutput = $true
 $psi.RedirectStandardError = $true
 $psi.UseShellExecute = $false
 $psi.CreateNoWindow = $true
 $proc = [System.Diagnostics.Process]::Start($psi)
 $outTask = $proc.StandardOutput.ReadToEndAsync()
 $errTask = $proc.StandardError.ReadToEndAsync()
 $completed = $proc.WaitForExit($TimeoutSeconds * 1000)
 if (-not $completed) {
   try { taskkill /PID $proc.Id /T /F | Out-Null } catch {}
   $proc.WaitForExit()
 }
 $outText = $outTask.Result
 $errText = $errTask.Result
 Set-Content -LiteralPath $stdout -Value $outText -Encoding utf8
 Set-Content -LiteralPath $stderr -Value $errText -Encoding utf8
 $exit = if ($completed) { $proc.ExitCode } else { $null }
 $text = $outText
 $marker = ($text -match 'H1_OPEN_END PASS')
 $status = if (-not $completed) { 'TIMEOUT' } elseif ($case -like 'fault*' -and $exit -eq 0 -and $text -match 'H1_FAULT .* PASS') { 'PASS' } elseif ($case -like 'fault*' -and $activity -eq 'on' -and $exit -eq 1 -and $text -match 'H1_FAULT .* caught=1 .* FAIL') { 'KNOWN_FAILURE' } elseif ($case -eq 'mutation' -and $exit -eq 1 -and $text -match 'H1_OPEN_END FAIL') { 'MUTATION_DETECTED' } elseif ($case -eq 'fallback' -and $activity -eq 'on' -and $exit -eq -1073741819 -and $text -match 'H1_OPEN_BEGIN fallback') { 'KNOWN_FAILURE' } elseif ($exit -eq 0 -and $marker) { 'PASS' } else { 'FAIL' }
 $results += [pscustomobject]@{case=$case;reader=$type;activity=$activity;status=$status;exit_code=$exit;marker=$marker;stdout=$stdout;stderr=$stderr}
 Write-Output "$id $status exit=$exit"
 $proc.Dispose()
}}}
$report=[pscustomobject]@{configuration=$Configuration;binary=$exe;binary_sha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash;run_directory=$run;results=$results;timeout_seconds=$TimeoutSeconds;strict=$Strict.IsPresent}
$report | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $run 'results.json') -Encoding utf8
Write-Output "H1_REPORT $run\results.json"
$allowed = if ($Strict) { @('PASS','MUTATION_DETECTED') } else { @('PASS','MUTATION_DETECTED','KNOWN_FAILURE') }
if (@($results | Where-Object { $_.status -notin $allowed }).Count) { exit 1 }
exit 0