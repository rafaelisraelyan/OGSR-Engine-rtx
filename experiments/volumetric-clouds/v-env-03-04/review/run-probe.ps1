param([Parameter(Mandatory)][ValidatePattern('^[a-z0-9_-]+$')][string] $Run,
    [ValidatePattern('^[a-z0-9_-]+$')][string] $BuildFrom,
    [switch] $Timing, [switch] $Sky, [switch] $Ap, [switch] $Twilight, [switch] $Celestial, [switch] $Lunar, [switch] $Unified)
$ErrorActionPreference = 'Stop'
if (-not $BuildFrom) { $BuildFrom = $Run }
$exe = Join-Path (Split-Path $PSScriptRoot) "build/$BuildFrom/OGSRAtmosphereTransportProbe.exe"
$folder = Join-Path $PSScriptRoot "runs/$Run"
$output = Join-Path $folder 'raw'
if ((Test-Path -LiteralPath $output) -or (Test-Path -LiteralPath (Join-Path $folder 'run.json'))) {
    throw 'Run directory is already in use'
}
[IO.Directory]::CreateDirectory($folder) | Out-Null
$flags = @('"' + $output + '"')
if ($Timing) { $flags += '--timing' }
if ($Sky) { $flags += '--sky' }
if ($Twilight) { $flags += '--twilight-ap' }
if ($Celestial) { $flags += '--celestial' }
if ($Lunar) { $flags += '--lunar' }
if ($Unified) { $flags += '--unified' }
if ($Ap) { $flags += '--ap' }
$metadata = [ordered]@{
    executable = $exe
    sha256 = (Get-FileHash -LiteralPath $exe).Hash
    arguments = $flags
    start_moscow = [DateTimeOffset]::UtcNow.ToOffset([TimeSpan]::FromHours(3)).ToString('o')
}
$start = @{
    FilePath = $exe
    ArgumentList = $flags
    WorkingDirectory = $folder
    WindowStyle = 'Hidden'
    PassThru = $true
    RedirectStandardOutput = Join-Path $folder 'stdout.log'
    RedirectStandardError = Join-Path $folder 'stderr.log'
}
$p = Start-Process @start
$metadata.timed_out = -not $p.WaitForExit(180000)
if ($metadata.timed_out) { $p.Kill(); $p.WaitForExit() }
$metadata.exit_code = $p.ExitCode
$metadata.end_moscow = [DateTimeOffset]::UtcNow.ToOffset([TimeSpan]::FromHours(3)).ToString('o')
$metadata | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $folder 'run.json') -Encoding utf8
$metadata | ConvertTo-Json
if ($metadata.exit_code -ne 0 -or $metadata.timed_out) { exit 1 }
exit 0

