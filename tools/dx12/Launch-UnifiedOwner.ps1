#requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$RuntimeRoot,
    [ValidateSet('FULL','FULL-HDR','ContactOff','ContactOn','R4')][string]$Mode='FULL',
    [string]$KitRoot=$PSScriptRoot,
    [string]$RunHome=(Join-Path $env:LOCALAPPDATA 'OGSR-UnifiedOwner'),
    [ValidatePattern('^[a-zA-Z0-9][a-zA-Z0-9-]{0,62}$')][string]$RunId=([Guid]::NewGuid().ToString('N')),
    [switch]$Menu,
    [switch]$PlanOnly,
    [switch]$ShadowProjectionTimingLog
)
$ErrorActionPreference='Stop'
function Fingerprint([string]$Path) {
    $file=Get-Item -LiteralPath $Path
    if($file.PSIsContainer){throw "Ожидается файл: $Path"}
    [ordered]@{path=$file.FullName;bytes=$file.Length;sha256=(Get-FileHash -LiteralPath $file.FullName).Hash}
}
$runtime=(Get-Item -LiteralPath $RuntimeRoot).FullName
if(!(Test-Path -LiteralPath $runtime -PathType Container)){throw 'RuntimeRoot должен быть выделенной установкой'}
$originalFs=Fingerprint (Join-Path $runtime 'fsgame.ltx')
$fsSource=Get-Content -LiteralPath $originalFs.path -Raw
$appAlias='(?im)^\s*\$app_data_root\$\s*=\s*true\s*\|\s*false\s*\|\s*(?<path>[^\r\n]+)$'
$found=[regex]::Matches($fsSource,$appAlias)
if($found.Count -ne 1){throw 'Ожидается ровно один абсолютный app_data_root в fsgame.ltx'}
$appOriginal=$found[0].Groups['path'].Value.Trim()
if(![IO.Path]::IsPathFullyQualified($appOriginal)){throw 'app_data_root должен быть абсолютным'}
$save=Fingerprint (Join-Path $appOriginal 'savedgames/b23_jupiter.scop')

$launchWorkspaceParent=[IO.Path]::GetFullPath($RunHome).TrimEnd('\','/')
$run=[IO.Path]::GetFullPath((Join-Path $launchWorkspaceParent $RunId))
$fsRun=Join-Path $run 'fsgame-unified.ltx'
if($fsRun -notmatch '^[A-Za-z]:[\\/][A-Za-z0-9\\/_.-]+$' -or $fsRun.Length -ge 240){
    throw 'Изолированный путь fsgame.ltx должен быть коротким ASCII-путём без пробелов. Укажите -RunHome.'
}
if($run.StartsWith($runtime.TrimEnd('\','/')+'\',[StringComparison]::OrdinalIgnoreCase) -or
   $run -ieq $runtime){
    throw 'Изолированный run должен находиться вне игровой установки.'
}
$current=$launchWorkspaceParent
while($current){
    if(Test-Path -LiteralPath $current){
        $folder=Get-Item -LiteralPath $current -Force
        if(!$folder.PSIsContainer -or ($folder.Attributes -band [IO.FileAttributes]::ReparsePoint)){
            throw "Каталог запуска проходит через файл или reparse point: $current"
        }
    }
    $up=[IO.Directory]::GetParent($current)
    if(!$up){break}
    $current=$up.FullName
}
$isolatedApp=Join-Path $run 'appdata'
$mappedFs=[regex]::Replace($fsSource,$appAlias,[Text.RegularExpressions.MatchEvaluator]{
    param($match)
    '$app_data_root$ = true| false| '+$isolatedApp+'\'
})
$encoding=[Text.UTF8Encoding]::new($false)
$generatedHash=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($encoding.GetBytes($mappedFs)))

$isR4=$Mode -eq 'R4'
$role=if($isR4){'R4-CONTROL'}else{'NATIVE-FULL'}
$dir=Join-Path (Get-Item -LiteralPath $KitRoot).FullName $role
$manifest=Get-Content -LiteralPath (Join-Path $dir 'manifest.json') -Raw|ConvertFrom-Json
if($manifest.role -ne $role -or $manifest.verdict -ne 'INTEGRATION CANDIDATE — PENDING REVIEW'){
    throw "Комплект $role не соответствует текущей поставке"
}
foreach($entry in $manifest.files){
    $actual=Fingerprint (Join-Path $dir $entry.name)
    if($entry.sha256 -ne $actual.sha256 -or $entry.bytes -ne $actual.bytes){
        throw "Файл комплекта изменился: $($actual.path)"
    }
}

# Точная матрица используемых production-переключателей. Экспериментальные
# кеши и режимы измерений остаются доступны через прежний стенд.
$full=[ordered]@{
    STATIC_SCENE='1'; M23='0'; RIGID='1'; SKINNED='1'; DETAILS='1'
    LIGHTING='1'; SUN='1'; LOCAL_LIGHTS='1'; HEMI='1'
    SHADOWS='1'; SUN_SHADOWS='1'; DYNAMIC_SUN_SHADOWS='1'; LOCAL_SHADOWS='1'
    ADAPTIVE_SHADOWS='1'; ADAPTIVE_SHADOW_BUDGET_BYTES='536870912'; ADAPTIVE_SHADOW_RESERVE_BYTES='0'
    SUN_PROFILE='legacy'; SUN_CASCADES='3'; SUN_RESOLUTION='2048'; SUN_FILTER='auto'; LOCAL_FILTER='auto'
    RECEIVER_PLANE_SUN='1'; STABLE_LOCAL_PRIORITY='1'; LOCAL_SHADOW_BANKS='1'
    GR='parallel'; GR_WORKERS='2'; GR_GRAIN='256'; COMMAND_LISTS='parallel'
    TRANSPARENCY='1'; LIT_DECALS='1'; SOURCE_ALPHA_TEST='1'; TERRAIN_DETAIL='1'
    WATER='1'; PUDDLES='1'; LEGACY_WATER_SSR='0'
    PARTICLES='1'; PARTICLE_SUBMISSIONS='1'; PARTICLE_CAPTURE='0'
    NATIVE_SCREEN_UI='1'; HUD3D='1'; HUD_CONTACT_SHADOWS=('0','1')[$Mode -eq 'ContactOn']
    SCENE_LOG='1'; TRACE_LIGHTS='1'; SCENE_VIEW='0'; VALIDATION='0'
    SHADOW_CACHE='0'; SHADOW_STATIC_CACHE='0'; SHADOW_BATCHING='0'
    SHADOW_CASTER_PREPARATION='0'; CLUSTERED_LIGHTING='0'; DETAIL_SUN_SHADOWS='0'
}
$flags=[ordered]@{}
$start=[Diagnostics.ProcessStartInfo]::new()
$start.FileName=Join-Path $dir 'xrEngine.exe'
$start.WorkingDirectory=$runtime
$start.UseShellExecute=$false
$inherited=@($start.Environment.Keys|Where-Object {$_ -like 'OGSR_DX12_GAME_*'}|Sort-Object)
foreach($key in $inherited){[void]$start.Environment.Remove($key)}
if(!$isR4){
    if($Mode -eq 'FULL-HDR'){$full['HDR']='1'}
    if($ShadowProjectionTimingLog){$full['TRACE_SHADOW_PROJECTIONS']='1'}
    foreach($entry in $full.GetEnumerator()){
        $name='OGSR_DX12_GAME_'+$entry.Key
        $flags[$name]=$entry.Value
        $start.Environment[$name]=$entry.Value
    }
}
foreach($arg in '-fsltx',$fsRun,'-nogameintro','-log','-ltx','user-unified.ltx'){$start.ArgumentList.Add($arg)}
if(!$isR4){$start.ArgumentList.Add('-dx12_native_game'); $start.ArgumentList.Add('-SceneLog')}
if(!$Menu){$start.ArgumentList.Add('-start');$start.ArgumentList.Add('server(b23_jupiter/single/alife/load)')}
$plan=[ordered]@{
    status=$manifest.verdict; mode=$Mode; role=$role; id=$manifest.id
    integrationCommit=$manifest.integrationCommit; integrationTree=$manifest.integrationTree
    actualBuild=$manifest.actualBuild; executable=Fingerprint $start.FileName
    executableArguments=@($start.ArgumentList); runtimeRoot=$runtime; originalFsgame=$originalFs
    processFsgame=[ordered]@{path=$fsRun;sha256=$generatedHash;appData=$isolatedApp}
    logs=(Join-Path $isolatedApp 'logs'); save=$save
    resourceRoots=@('gamedata','levels','localization','resources','patches'|ForEach-Object {Join-Path $runtime $_})
    shaders=Join-Path $runtime 'gamedata/shaders'; textures=Join-Path $runtime 'gamedata/textures'
    renderer=if($isR4){'R4'}else{'Native DX12'}
    featureScope=if($isR4){'Штатный R4'}else{'Static + rigid + skeletal + details, adaptive local shadows + CSM, game weather lighting/water, selected particles, HUD and UI'}
    configuredEnvironment=$flags; replacedChildEnvironmentNames=$inherited; menuFirst=[bool]$Menu
}
$json=$plan|ConvertTo-Json -Depth 12
if($PlanOnly){$json; return}
if(Get-Process -Name 'xrEngine' -ErrorAction SilentlyContinue){throw 'Завершите предыдущий процесс xrEngine перед следующим запуском'}
if(Test-Path -LiteralPath $run){throw "Run уже существует: $run"}
New-Item -ItemType Directory -Path (Join-Path $isolatedApp 'savedgames') -Force|Out-Null
[IO.File]::WriteAllText($fsRun,$mappedFs,$encoding)
$saveCopy=Join-Path $isolatedApp 'savedgames/b23_jupiter.scop'
[IO.File]::Copy($save.path,$saveCopy,$false)
if((Fingerprint $saveCopy).sha256 -ne $save.sha256){throw 'Копия сохранения не соответствует baseline'}
[IO.File]::WriteAllText((Join-Path $run 'effective-launch.json'),$json,$encoding)
$json
$process=[Diagnostics.Process]::Start($start)
try{
    $process.WaitForExit()
    Write-Output "xrEngine exit $($process.ExitCode). Логи: $($plan.logs)"
}finally{$process.Dispose()}
