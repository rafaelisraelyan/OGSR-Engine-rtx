param([ValidateSet('Debug','Release')][string]$Configuration = 'Debug',[ValidateRange(1,3600)][int]$TimeoutSeconds = 2)
$ErrorActionPreference = 'Stop'
# Exercise the actual regression runner in a separate PowerShell process.
# Its expected failure (exit 1 + TIMEOUT) is a successful mutation detection here.
$runner = Join-Path $PSScriptRoot 'h1_run.ps1'
$powershell = (Get-Command powershell.exe -ErrorAction Stop).Source
$output = & $powershell -NoProfile -ExecutionPolicy Bypass -File $runner -Configuration $Configuration -TimeoutSeconds $TimeoutSeconds -Strict -TimeoutMutation
$runnerExit = $LASTEXITCODE
$output | Write-Output
$reportLine = @($output | Where-Object { $_ -match '^H1_REPORT ' })
if ($runnerExit -ne 1 -or $reportLine.Count -ne 1) { throw "Expected runner exit 1 and one report, got $runnerExit" }
$reportPath = $reportLine[0].Substring('H1_REPORT '.Length)
$report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
if (-not $report.strict -or -not $report.timeout_mutation -or $report.timeout_seconds -ne $TimeoutSeconds -or
    $report.binary_sha256 -ne $report.binary_sha256_after -or @($report.results).Count -ne 1 -or
    $report.results[0].case -ne 'timeout' -or $report.results[0].status -ne 'TIMEOUT') {
    throw 'Main runner did not report expected TIMEOUT'
}
$stdout = Get-Content -LiteralPath $report.results[0].stdout -Raw
if ($stdout -notmatch 'H1_OPEN_BEGIN timeout reader off') { throw 'Intentional hang did not reach expected marker' }
Write-Output "H1_TIMEOUT_MUTATION DETECTED runner_exit=$runnerExit report=$reportPath"
exit 0
