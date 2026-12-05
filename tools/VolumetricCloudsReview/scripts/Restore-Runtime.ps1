param(
    [Parameter(Mandatory)][string]$Denoise02Zip,
    [Parameter(Mandatory)][string]$Denoise01Zip,
    [Parameter(Mandatory)][string]$Output,
    [string]$Baseline02EZip
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$root = Split-Path -Parent $PSScriptRoot
$archives = Get-Content -Raw -LiteralPath (Join-Path $root 'evidence/archives.json') | ConvertFrom-Json

function Open-PinnedZip($File, $Name) {
    $item = $archives | Where-Object Name -CEQ $Name
    $resolved = (Resolve-Path -LiteralPath $File).ProviderPath
    if (!$item -or (Get-FileHash -LiteralPath $resolved).Hash.ToLowerInvariant() -cne $item.sha256) {
        throw "SHA-256 не совпал для $Name"
    }
    return [IO.Compression.ZipFile]::OpenRead($resolved)
}

function Write-Member($Entry, [string]$Destination) {
    if (!$Entry) { throw "Отсутствует архивный вход для $Destination" }
    [void][IO.Directory]::CreateDirectory((Split-Path -Parent $Destination))
    [IO.Compression.ZipFileExtensions]::ExtractToFile($Entry, $Destination, $false)
}

function Write-Subtree($Zip, [string]$Prefix, [string]$Destination, [string]$Extensions) {
    $items = @($Zip.Entries | Where-Object { $_.FullName.StartsWith($Prefix,[StringComparison]::Ordinal) -and $_.FullName -match $Extensions })
    if (!$items.Count) { throw "Пустая архивная выборка $Prefix" }
    foreach ($entry in $items) {
        $relative = $entry.FullName.Substring($Prefix.Length)
        if ($relative -match '(^/|(^|/)\.\.?(/|$)|[\\:])') { throw "Небезопасный путь $relative" }
        Write-Member $entry (Join-Path $Destination $relative)
    }
    return $items.Count
}

$dest = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if (Test-Path -LiteralPath $dest) { throw 'Для runtime требуется новый каталог' }
$current = Open-PinnedZip $Denoise02Zip 'V-DENOISE-02-review.zip'
try {
    $prior = Open-PinnedZip $Denoise01Zip 'V-DENOISE-01-review.zip'
    try {
        [void][IO.Directory]::CreateDirectory($dest)
        $r4 = Join-Path $dest 'V-DENOISE-02/build/r4'
        $r10 = Join-Path $dest 'V-DENOISE-01/build/r10'
        $filter = '\.(exe|dxbc|bin|json|rgba32f|hlsl|hlsli)$'
        $runtime4Count = Write-Subtree $current 'build/r4/runtime/' (Join-Path $r4 'runtime') $filter
        $runtime10Count = Write-Subtree $prior 'build/r10/runtime/' (Join-Path $r10 'runtime') $filter
        $hybridCount = Write-Subtree $prior 'controls/hybrid/' (Join-Path $dest 'V-DENOISE-01/controls/hybrid') '\.(dxbc|sha256)$'
        foreach ($target in @(@{Dir=$r4;Zip=$current;Version='r4'},@{Dir=$r10;Zip=$prior;Version='r10'})) {
            $version = $target.Version
            Write-Member ($target.Zip.GetEntry("build/$version/products.sha256")) (Join-Path $target.Dir 'products.sha256')
            foreach ($line in Get-Content -LiteralPath (Join-Path $target.Dir 'products.sha256')) {
                $parts = $line -split '  ', 2
                if ($parts.Count -ne 2 -or $parts[1] -match '[/\\:]') { throw 'Неверная запись продуктов' }
                $actual = (Get-FileHash -LiteralPath (Join-Path $target.Dir "runtime/$($parts[1])")).Hash.ToLowerInvariant()
                if ($actual -cne $parts[0]) { throw "Несовпадение продукта $version/$($parts[1])" }
            }
        }
        Write-Member ($current.GetEntry('build/r4/manifest.json')) (Join-Path $r4 'manifest.json')
        foreach ($tag in 'V-DENOISE-01','V-DENOISE-02') {
            Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot "frozen/$tag") -File | ForEach-Object {
                Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $dest "$tag/$($_.Name)")
            }
        }
        $objects = 0
        if ($Baseline02EZip) {
            $baseline = Open-PinnedZip $Baseline02EZip 'V-ENV-06B-02B-02E-review.zip'
            try {
                foreach ($object in Get-Content -Raw -LiteralPath (Join-Path $root 'evidence/02e-objects.json') | ConvertFrom-Json) {
                    $file = Join-Path $dest ('objects-02E/' + [IO.Path]::GetFileName($object.entry))
                    Write-Member ($baseline.GetEntry($object.entry)) $file
                    if ((Get-FileHash -LiteralPath $file).Hash.ToLowerInvariant() -cne $object.sha256) { throw "Неверный OBJ $file" }
                    $objects += 1
                }
            } finally { $baseline.Dispose() }
        }
        [PSCustomObject]@{ Output=$dest; RuntimeR4=$runtime4Count; RuntimeR10=$runtime10Count; Hybrid=$hybridCount; Objects02E=$objects } | ConvertTo-Json
    } finally { $prior.Dispose() }
} finally { $current.Dispose() }
