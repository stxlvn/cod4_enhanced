param(
    [Parameter(Mandatory = $true)][string[]]$Pairs,   # names: <QADir>\<name>_host.txt + <QADir>\<name>_partner.txt
    [string]$Tag = 'batch',
    [int]$Timeout = 360,
    [string]$QADir = '',                              # default: the repo's qa folder
    [string]$Out = '',                                # default: the repo's qa-out folder (git-ignored)
    [string[]]$Dirs = @(),                            # default: <TestRoot>\cod4-a (host), <TestRoot>\cod4-b (partner)
    [int]$PortBase = 0                                # 0: the step files' ports (host 28960, partner 28961); else host
                                                      # PortBase, partner PortBase+1 (another agent's games on 28960/61)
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
# Other agents' game runs on this PC (env COD4COOP_QA_LOCK = a lock folder they use too, e.g. the MW2 tools' local\qa.lock):
# each pair takes it (mkdir), waits while someone else holds it (taken over only when the folder is older than 3 hours and
# none of the other games ran for 2 minutes: the MW2 tools hold it over a whole queue of tests, which waits for quiet, so an
# old lock is no sign of a dead holder), waits for the other games named in COD4COOP_QA_OTHER_GAMES (default iw4x-sp, iw4sp)
# to end, and releases it after the pair. Without the variable nothing is locked.
$lock = $env:COD4COOP_QA_LOCK
$otherGames = if ($env:COD4COOP_QA_OTHER_GAMES) { $env:COD4COOP_QA_OTHER_GAMES -split ',' } else { @('iw4x-sp', 'iw4sp') }
$holder = "cod4 run_batch pid $PID"
function Enter-QALock {
    if (-not $lock) { return }
    $waited = $false
    $otherSeen = Get-Date
    while ($true) {
        try { New-Item -ItemType Directory -Path $lock -ErrorAction Stop | Out-Null; break } catch { }
        if (Get-Process -Name $otherGames -ErrorAction SilentlyContinue) { $otherSeen = Get-Date }
        $age = try { ((Get-Date) - (Get-Item $lock -ErrorAction Stop).CreationTime).TotalMinutes } catch { 0 }
        # (a holder whose games ran in the last 2 minutes is alive, however old its lock: another agent's long batch)
        if ($age -gt 180 -and ((Get-Date) - $otherSeen).TotalSeconds -gt 120) {
            "[$Tag] qa lock ${lock}: stale ($([int]$age) min), taking it"
            Remove-Item -Recurse -Force $lock -ErrorAction SilentlyContinue
            continue
        }
        if (-not $waited) { "[$Tag] qa lock ${lock}: held by '$(Get-Content (Join-Path $lock 'holder') -ErrorAction SilentlyContinue)', waiting"; $waited = $true }
        Start-Sleep -Seconds 3
    }
    Set-Content -Path (Join-Path $lock 'holder') -Value $holder -Encoding ascii
    $i = 0
    while (Get-Process -Name $otherGames -ErrorAction SilentlyContinue) {
        if ($i -eq 0) { "[$Tag] another agent's game is still running: waiting for it" }
        $i++
        if ($i -gt 100) { "[$Tag] it is still running after 5 minutes, going on"; break }
        Start-Sleep -Seconds 3
    }
}
function Exit-QALock {
    if (-not $lock) { return }
    # released only by its holder: the folder may meanwhile belong to another caller (taken over as stale)
    if ((Get-Content (Join-Path $lock 'holder') -ErrorAction SilentlyContinue) -eq $holder) { Remove-Item -Recurse -Force $lock -ErrorAction SilentlyContinue }
}
$logDir = Join-Path $Out "logs\batch\$Tag"
New-Item -ItemType Directory -Force $logDir | Out-Null
foreach ($pair in $Pairs) {
    $host_ = Join-Path $QADir "${pair}_host.txt"
    $partner = Join-Path $QADir "${pair}_partner.txt"
    if (-not (Test-Path $host_) -or -not (Test-Path $partner)) { "[$Tag] ${pair}: step files missing"; continue }
    if ($PortBase) {
        # copies of the two step files on the other ports: the host binds coop_port PortBase, the partner PortBase+1 and
        # connects to the host's
        $tmp = Join-Path $Out "tmp"
        New-Item -ItemType Directory -Force $tmp | Out-Null
        $moved = @()
        foreach ($f in @($host_, $partner)) {
            $text = [IO.File]::ReadAllText($f) -replace '\b28961\b', ($PortBase + 1) -replace '\b28960\b', $PortBase
            if ($f -eq $host_) { $text = "set coop_port $PortBase`r`n" + $text }
            $copy = Join-Path $tmp (Split-Path $f -Leaf)
            [IO.File]::WriteAllText($copy, $text)
            $moved += $copy
        }
        $host_, $partner = $moved
    }
    Enter-QALock
    $start = Get-Date
    "[$Tag] ==== $pair at $($start.ToString('HH:mm:ss'))"
    & (Join-Path $PSScriptRoot 'run_test.ps1') -Dirs ($Dirs -join ',') -QA "$host_,$partner" -Timeout $Timeout -Tag "$Tag-$pair" -TestRoot $testRoot -PairMode 1280x720 -PairStep 330
    Exit-QALock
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
