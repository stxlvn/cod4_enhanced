param(
    [Parameter(Mandatory = $true)][string[]]$Pairs,   # names: <QADir>\<name>_host.txt + <QADir>\<name>_partner.txt
    [string]$Tag = 'batch',
    [int]$Timeout = 360,
    [string]$QADir = '',                              # default: the repo's qa folder
    [string]$Out = '',                                # default: the repo's qa-out folder (git-ignored)
    [string[]]$Dirs = @()                             # default: <TestRoot>\cod4-a (host), <TestRoot>\cod4-b (partner)
)
# Runs pair tests one after the other with run_test.ps1 (two test copies) and keeps each run's evidence, since the next run
# deletes coop.log: <Out>\logs\batch\<tag>\<pair>_<copy>.log (coop.log), <pair>_<copy>_console.log (script errors), and the new
# screenshots of each copy in <Out>\shots\batch\<tag>\<pair>\<copy>_NN.jpg. ASCII only (Windows PowerShell 5.1 reads it as ANSI).
#   powershell -ExecutionPolicy Bypass -File tools\qa\run_batch.ps1 -Pairs survey_killhouse,save_down -Tag mytest
#   python -I tools\qa\survey_report.py qa-out\logs\batch\mytest
# Test root and real install: env COD4COOP_TESTROOT and COD4_INSTALL, as in run_test.ps1.
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not $QADir) { $QADir = Join-Path $repo 'qa' }
if (-not $Out) { $Out = Join-Path $repo 'qa-out' }
$testRoot = if ($env:COD4COOP_TESTROOT) { $env:COD4COOP_TESTROOT } else { 'D:\coop-test' }
$Dirs = @($Dirs | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
if ($Dirs.Count -eq 0) { $Dirs = @((Join-Path $testRoot 'cod4-a'), (Join-Path $testRoot 'cod4-b')) }
$Pairs = @($Pairs | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$logDir = Join-Path $Out "logs\batch\$Tag"
New-Item -ItemType Directory -Force $logDir | Out-Null
foreach ($pair in $Pairs) {
    $host_ = Join-Path $QADir "${pair}_host.txt"
    $partner = Join-Path $QADir "${pair}_partner.txt"
    if (-not (Test-Path $host_) -or -not (Test-Path $partner)) { "[$Tag] ${pair}: step files missing"; continue }
    $start = Get-Date
    "[$Tag] ==== $pair at $($start.ToString('HH:mm:ss'))"
    & (Join-Path $PSScriptRoot 'run_test.ps1') -Dirs ($Dirs -join ',') -QA "$host_,$partner" -Timeout $Timeout -Tag "$Tag-$pair" -TestRoot $testRoot -PairMode 1280x720 -PairStep 330
    $shotDir = Join-Path $Out "shots\batch\$Tag\$pair"
    New-Item -ItemType Directory -Force $shotDir | Out-Null
    $names = @('host', 'partner')
    for ($i = 0; $i -lt $Dirs.Count; $i++) {
        $d = $Dirs[$i]
        Copy-Item -Force (Join-Path $d 'cod4coop\coop.log') (Join-Path $logDir "${pair}_$($names[$i]).log") -ErrorAction SilentlyContinue
        Copy-Item -Force (Join-Path $d 'iw3sp_data\console.log') (Join-Path $logDir "${pair}_$($names[$i])_console.log") -ErrorAction SilentlyContinue
        $n = 0
        Get-ChildItem (Join-Path $d 'iw3sp_data\screenshots') -Filter *.jpg -ErrorAction SilentlyContinue |
            Where-Object { $_.LastWriteTime -ge $start } | Sort-Object LastWriteTime | ForEach-Object {
                $n++
                Copy-Item $_.FullName (Join-Path $shotDir ('{0}_{1:D2}.jpg' -f $names[$i], $n))
            }
        "[$Tag] $pair $($names[$i]): $n frame(s)"
    }
}
"[$Tag] batch done at $((Get-Date).ToString('HH:mm:ss'))"
