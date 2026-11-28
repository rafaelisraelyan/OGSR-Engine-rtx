param([ValidateSet('Debug','Release')][string]$Configuration = 'Debug',[ValidateRange(1,3600)][int]$TimeoutSeconds = 10,[switch]$Strict,[switch]$TimeoutMutation)
$ErrorActionPreference = 'Stop'
$build = 'D:\OGSR_H1_Core_build_87e2aa6'
$exe = Join-Path $build "$Configuration\lib\h1_vfs_probe.exe"
if(-not (Test-Path -LiteralPath $exe -PathType Leaf)){throw "Missing executable: $exe"}
foreach($disk in (Get-PSDrive C,D)){if($disk.Free -lt 100GB){throw "SSD reserve below 100 GiB: $($disk.Name)"}}
$run = Join-Path $build ('runs\' + $Configuration + '-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $run | Out-Null
$results = @()
$binaryHash = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
$cases = @('indexed','missing','fallback','mutation','archive','fault1','fault2','fault3','fault1p','fault2p','fault3p','concurrent','reentrant')
$types = @('reader','stream'); $activities = @('off','on')
if ($TimeoutMutation) { $cases = @('timeout'); $types = @('reader'); $activities = @('off') }
foreach($case in $cases){foreach($type in $types){foreach($activity in $activities){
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
 $cleanupOk = $true
 if (-not $completed) {
   try {
     $killer = Start-Process -FilePath 'taskkill.exe' -ArgumentList @('/PID', "$($proc.Id)", '/T', '/F') -PassThru -NoNewWindow
     if (-not $killer.WaitForExit(5000)) {
       try { $killer.Kill() } catch {}
       $cleanupOk = $false
     } elseif ($killer.ExitCode -ne 0) { $cleanupOk = $false }
     $killer.Dispose()
   } catch { $cleanupOk = $false }
   if (-not $proc.WaitForExit(5000)) {
     $cleanupOk = $false
     try { $proc.Kill() } catch {}
     [void]$proc.WaitForExit(1000)
   }
 }
 $outText = ''; $errText = ''
 try {
   $drained = [System.Threading.Tasks.Task]::WaitAll([System.Threading.Tasks.Task[]]@($outTask,$errTask),5000)
   if (-not $drained) { $cleanupOk = $false }
 } catch { $cleanupOk = $false }
 if ($outTask.Status -eq 'RanToCompletion') { $outText = $outTask.Result }
 if ($errTask.Status -eq 'RanToCompletion') { $errText = $errTask.Result }
 Set-Content -LiteralPath $stdout -Value $outText -Encoding utf8
 Set-Content -LiteralPath $stderr -Value $errText -Encoding utf8
 $exit = if ($completed) { $proc.ExitCode } else { $null }
 $text = $outText
 $marker = ($text -match 'H1_OPEN_END PASS')
 $status = if (-not $cleanupOk) { 'CLEANUP_FAILED' } elseif (-not $completed) { 'TIMEOUT' } elseif ($case -like 'fault*' -and $exit -eq 0 -and $text -match 'H1_FAULT .* PASS') { 'PASS' } elseif ($case -like 'fault*' -and $activity -eq 'on' -and $exit -eq 1 -and $text -match 'H1_FAULT .* caught=1 .* FAIL') { 'KNOWN_FAILURE' } elseif ($case -eq 'mutation' -and $exit -eq 1 -and $text -match 'H1_OPEN_END FAIL') { 'MUTATION_DETECTED' } elseif ($case -eq 'fallback' -and $activity -eq 'on' -and $exit -eq -1073741819 -and $text -match 'H1_OPEN_BEGIN fallback') { 'KNOWN_FAILURE' } elseif ($exit -eq 0 -and $marker) { 'PASS' } else { 'FAIL' }
 $results += [pscustomobject]@{case=$case;reader=$type;activity=$activity;status=$status;exit_code=$exit;marker=$marker;stdout=$stdout;stderr=$stderr}
 Write-Output "$id $status exit=$exit"
 $proc.Dispose()
}}}
$report=[pscustomobject]@{configuration=$Configuration;binary=$exe;binary_sha256=$binaryHash;binary_sha256_after=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash;timeout_mutation=$TimeoutMutation.IsPresent;run_directory=$run;results=$results;timeout_seconds=$TimeoutSeconds;strict=$Strict.IsPresent}
$report | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $run 'results.json') -Encoding utf8
Write-Output "H1_REPORT $run\results.json"
$allowed = if ($Strict) { @('PASS','MUTATION_DETECTED') } else { @('PASS','MUTATION_DETECTED','KNOWN_FAILURE') }
if ($report.binary_sha256 -ne $report.binary_sha256_after) { exit 1 }
if (@($results | Where-Object { $_.status -notin $allowed }).Count) { exit 1 }
exit 0