param([ValidateSet('Debug','Release')][string]$Configuration = 'Debug',[int]$TimeoutSeconds = 2)
$ErrorActionPreference = 'Stop'
$build = 'D:\OGSR_H1_Core_build_87e2aa6'
$exe = Join-Path $build "$Configuration\lib\h1_vfs_probe.exe"
if(-not (Test-Path -LiteralPath $exe -PathType Leaf)){throw "Missing executable: $exe"}
$run = Join-Path $build ('runs\timeout-mutation-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $run | Out-Null
$fixture = Join-Path $run 'fixture'; New-Item -ItemType Directory -Path $fixture | Out-Null
$stdout = Join-Path $run 'timeout.stdout.log'; $stderr = Join-Path $run 'timeout.stderr.log'
$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = $exe
$psi.Arguments = "timeout `"$fixture`" reader off"
$psi.RedirectStandardOutput = $true
$psi.RedirectStandardError = $true
$psi.UseShellExecute = $false
$psi.CreateNoWindow = $true
$proc = [System.Diagnostics.Process]::Start($psi)
$outTask = $proc.StandardOutput.ReadToEndAsync()
$errTask = $proc.StandardError.ReadToEndAsync()
$completed = $proc.WaitForExit($TimeoutSeconds * 1000)
if (-not $completed) { try { taskkill /PID $proc.Id /T /F | Out-Null } catch {}; $proc.WaitForExit() }
Set-Content -LiteralPath $stdout -Value $outTask.Result -Encoding utf8
Set-Content -LiteralPath $stderr -Value $errTask.Result -Encoding utf8
$exit = if ($completed) { $proc.ExitCode } else { $null }
$text = $outTask.Result
$proc.Dispose()
Write-Output "timeout-mutation completed=$completed exit=$exit"
Write-Output "stdout:`n$text"
if (-not $completed) { Write-Output "H1_TIMEOUT_MUTATION DETECTED" } else { Write-Output "H1_TIMEOUT_MUTATION NOT_DETECTED" }
if (-not $completed) { exit 0 } else { exit 1 }
