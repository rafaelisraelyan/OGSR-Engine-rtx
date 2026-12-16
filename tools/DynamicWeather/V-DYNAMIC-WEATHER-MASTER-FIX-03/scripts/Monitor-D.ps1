param([int]$Seconds=900,[string]$Name='thermal01')
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath "$PSScriptRoot\..").Path
$folder=(Resolve-Path -LiteralPath "$root\phaseC").Path
if ($Name -notmatch '^[a-z0-9]+$' -or $Seconds -gt 1200 -or (Get-Item $folder).LinkType) { throw 'scope' }
$path=Join-Path $folder "$Name.csv"
$stream=[IO.File]::Open($path,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::ReadWrite)
$writer=[IO.StreamWriter]::new($stream,[Text.UTF8Encoding]::new($false))
$writer.AutoFlush=$true
try {
 $writer.WriteLine('unixMs,tz01dK,ectzdK,tz01Throttle,ectzThrottle,cpuMHz,loadPct,performanceLimitPct,limitFlags,game')
 $timer=[Diagnostics.Stopwatch]::StartNew()
 while ($timer.Elapsed.TotalSeconds -lt $Seconds -and !(Test-Path -LiteralPath "$folder\$Name.stop")) {
   $z=Get-CimInstance Win32_PerfFormattedData_Counters_ThermalZoneInformation -Property Name,HighPrecisionTemperature,ThrottleReasons
   $a=$z|Where-Object Name -eq '\_TZ.TZ01'
   $b=$z|Where-Object Name -eq '\_SB.ECTZ'
   $p=Get-CimInstance Win32_PerfFormattedData_Counters_ProcessorInformation -Filter "Name='_Total'" -Property ProcessorFrequency,PercentProcessorTime,PercentPerformanceLimit,PerformanceLimitFlags
   if(!$a -or !$b -or !$p) {throw 'thermal counters unavailable'}
   if((Get-PSDrive C).Free -lt 35gb -or (Get-PSDrive D).Free -lt 75gb){throw 'budget'}
   $writer.WriteLine((@([DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds(),$a.HighPrecisionTemperature,$b.HighPrecisionTemperature,$a.ThrottleReasons,$b.ThrottleReasons,$p.ProcessorFrequency,$p.PercentProcessorTime,$p.PercentPerformanceLimit,$p.PerformanceLimitFlags,[int][bool](Get-Process -Name xrEngine -ErrorAction SilentlyContinue)) -join ','))
   Start-Sleep -Milliseconds 850
 }
} finally { $writer.Dispose();$stream.Dispose() }
