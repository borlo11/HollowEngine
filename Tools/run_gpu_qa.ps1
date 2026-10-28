param(
    [int]$Frames=600,
    [int]$Warmup=120,
    [int]$Repeats=3,
    [string]$Output='build/gpu-qa-investigation/measurements',
    [string]$OnlyPattern='*'
)
$ErrorActionPreference='Stop'
$repo=Split-Path -Parent $PSScriptRoot
$binary=Join-Path $repo 'build/vs2026/bin/Release/AshValleyVisualAudit.exe'
if (!(Test-Path -LiteralPath $binary)) {throw 'Build Release AshValleyVisualAudit first.'}
$cases=@()
for ($repeat=1;$repeat -le $Repeats;$repeat++) {
    foreach ($mode in @('presented','offscreen','serialized')) {
        $cases+=@{Name=($mode+'-repeat-'+$repeat);Mode=$mode;VSync='off';Empty=$false;Cap=0;Quality='all';View='all'}
    }
    $cases+=@{Name=('paced-offscreen-repeat-'+$repeat);Mode='offscreen';VSync='off';Empty=$false;Cap=240;Quality='high';View='all'}
}
$cases+=@(
    @{Name='presented-vsync-on';Mode='presented';VSync='on';Empty=$false;Cap=0;Quality='high';View='all'},
    @{Name='presented-empty';Mode='presented';VSync='off';Empty=$true;Cap=0;Quality='high';View='main-street'},
    @{Name='offscreen-empty';Mode='offscreen';VSync='off';Empty=$true;Cap=0;Quality='high';View='main-street'},
    @{Name='serialized-empty';Mode='serialized';VSync='off';Empty=$true;Cap=0;Quality='high';View='main-street'},
    @{Name='offscreen-cap-240';Mode='offscreen';VSync='off';Empty=$false;Cap=240;Quality='high';View='main-street'},
    @{Name='offscreen-cap-120';Mode='offscreen';VSync='off';Empty=$false;Cap=120;Quality='high';View='main-street'},
    @{Name='presented-cap-120';Mode='presented';VSync='off';Empty=$false;Cap=120;Quality='high';View='main-street'}
)
foreach ($case in $cases) {
    if ($case.Name -notlike $OnlyPattern) {continue}
    $destination=Join-Path (Join-Path $repo $Output) $case.Name
    New-Item -ItemType Directory -Path $destination -Force | Out-Null
    $parameters=@('--output',$destination,'--benchmark-only','--mode',$case.Mode,'--vsync',$case.VSync,
        '--frames',$Frames,'--warmup',$Warmup,'--quality',$case.Quality,'--view',$case.View,'--cap-hz',$case.Cap)
    if ($case.Empty) {$parameters+='--empty'}
    Write-Output ('Running '+$case.Name)
    if (Get-Command nvidia-smi -ErrorAction SilentlyContinue) {
        nvidia-smi --query-gpu=name,driver_version,clocks.current.graphics,clocks.current.memory,utilization.gpu,power.draw --format=csv *> (Join-Path $destination 'hardware-before.csv')
    }
    & $binary @parameters *> (Join-Path $destination 'run.log')
    if ($LASTEXITCODE -ne 0) {Get-Content (Join-Path $destination 'run.log') -Tail 12;throw ('Failed '+$case.Name)}
    if (Get-Command nvidia-smi -ErrorAction SilentlyContinue) {
        nvidia-smi --query-gpu=name,driver_version,clocks.current.graphics,clocks.current.memory,utilization.gpu,power.draw --format=csv *> (Join-Path $destination 'hardware-after.csv')
    }
    Write-Output ('Completed '+$case.Name)
}
