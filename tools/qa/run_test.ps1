param(
    [string[]]$Dirs = @(),
    [int]$Timeout = 180,
    [string]$Tag = 'run',
    [string]$GameArgs = '+set r_fullscreen 0 +set r_mode 1280x720 +set developer 1 +set logfile 2 +set gpad_enabled 0',
    [string]$QA = '',
    [int]$Stagger = 4,
    [string]$TestRoot = $(if ($env:COD4COOP_TESTROOT) { $env:COD4COOP_TESTROOT } else { 'D:\coop-test' }),
    [string]$RealInstall = $(if ($env:COD4_INSTALL) { $env:COD4_INSTALL } else { 'D:\SteamLibrary\steamapps\common\Call of Duty 4' }),
    [string]$PairMode = '960x540',
    [int]$PairStep = 970
)
# Launch CoD4 TEST copies (iw3sp_mod.exe of the IW3SP-MOD fork, made by make_copies.ps1) and guard your real install.
#   powershell -ExecutionPolicy Bypass -File tools\qa\run_test.ps1 -QA qa\survey_killhouse_host.txt
#   powershell -ExecutionPolicy Bypass -File tools\qa\run_test.ps1 -Dirs D:\coop-test\cod4-a,D:\coop-test\cod4-b -QA a.txt,b.txt
# - -TestRoot (env COD4COOP_TESTROOT): the folder that holds the test copies; -Dirs defaults to <TestRoot>\cod4-a.
# - -RealInstall (env COD4_INSTALL): your own game folder, only read: the run fails loudly if anything in it was written.
# - Only iw3sp_mod.exe under $TestRoot may run; any iw3sp.exe / iw3sp_mod.exe / iw3mp.exe elsewhere is killed at once.
#   (iw3sp.exe is SteamStub-wrapped: started outside Steam it makes Steam start the REAL install. The test copies do not contain it.)
# - After the run, files in the real install written since the start are listed (there must be none).
# - QA: path of a step file for the co-op module's QA runner (env COD4COOP_QA); the run ends when the game quits or at $Timeout.
$Dirs = @($Dirs | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
if ($Dirs.Count -eq 0) { $Dirs = @(Join-Path $TestRoot 'cod4-a') }
if (-not (Test-Path $RealInstall)) { "[$Tag] refusing: real install '$RealInstall' not found (set -RealInstall or COD4_INSTALL)"; exit 2 }
$root = (Resolve-Path $TestRoot).Path.TrimEnd('\') + '\'
$start = Get-Date
foreach ($Dir in $Dirs) {
    if (-not ((Resolve-Path $Dir).Path.TrimEnd('\') + '\').StartsWith($root, 'OrdinalIgnoreCase')) { "[$Tag] refusing: $Dir is not under $TestRoot"; exit 2 }
    if (Test-Path (Join-Path $Dir 'iw3sp.exe')) { "[$Tag] refusing: $Dir contains iw3sp.exe (SteamStub)"; exit 2 }
}
# -QA a.txt or -QA a.txt,b.txt (one step file per copy, in the order of -Dirs)
$QAs = @($QA -split ',' | Where-Object { $_ } | ForEach-Object { (Resolve-Path $_).Path })
$ownPids = @{}
function Stop-Foreign {
    # Our own copies are never touched (a process that is exiting can report an empty ExecutablePath: p1g killed its own copy at quit).
    Get-CimInstance Win32_Process -Filter "name='iw3sp.exe' or name='iw3sp_mod.exe' or name='iw3mp.exe'" -ErrorAction SilentlyContinue |
        Where-Object { -not $ownPids.ContainsKey([int]$_.ProcessId) -and (-not $_.ExecutablePath -or $_.ExecutablePath -notlike "$root*") } |
        ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue; "[$Tag] WRONG INSTALL RUNNING (parent $($_.ParentProcessId)): $($_.ExecutablePath) -> killed" }
}
# The game's own "Optimize settings?" box (hardware config sum changed since the last run; localized title) stops a test copy
# at start (console.log ends at "sys_configSum"): any Yes/No box (IDYES 6 + IDNO 7) of a test copy gets No with BM_CLICK, no
# focus or mouse. The title is only logged: this file stays ASCII (Windows PowerShell 5.1 reads a .ps1 without BOM as ANSI).
Add-Type @"
using System; using System.Runtime.InteropServices; using System.Text;
public static class CoopDlg {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc f, IntPtr l);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] static extern IntPtr GetDlgItem(IntPtr h, int id);
  [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  public static string AnswerNo(uint want) {
    string r = null;
    EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p); if (p != want) return true;
      var c = new StringBuilder(64); GetClassName(h, c, 64); if (c.ToString() != "#32770") return true;
      var t = new StringBuilder(256); GetWindowText(h, t, 256); var title = t.ToString();
      var no = GetDlgItem(h, 7); if (no == IntPtr.Zero || GetDlgItem(h, 6) == IntPtr.Zero) return true;
      SendMessage(no, 0x00F5, IntPtr.Zero, IntPtr.Zero); r = title; return false; }, IntPtr.Zero);
    return r;
  }
}
"@
$launched = @()
for ($i = 0; $i -lt $Dirs.Count; $i++) {
    $Dir = $Dirs[$i]
    if ($QAs.Count -gt $i) { $env:COD4COOP_QA = $QAs[$i] } elseif ($QAs.Count -eq 1) { $env:COD4COOP_QA = $QAs[0] } else { Remove-Item Env:COD4COOP_QA -ErrorAction SilentlyContinue }
    if ($i -gt 0) { $until = (Get-Date).AddSeconds($Stagger); while ((Get-Date) -lt $until) { Start-Sleep -Milliseconds 200; Stop-Foreign } }
    Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $Dir '__iw3sp'), (Join-Path $Dir '__iw3sp_mod'), (Join-Path $Dir 'cod4coop/coop.log')
    # old crash dumps move aside, so a dump found after the run is this run's
    $md = Join-Path $Dir 'iw3sp_data/minidumps'
    if (Test-Path $md) { New-Item -ItemType Directory -Force (Join-Path $md 'old') | Out-Null; Get-ChildItem $md -Filter *.dmp | Move-Item -Destination (Join-Path $md 'old') -Force }
    $exe = Join-Path $Dir 'iw3sp_mod.exe'
    $args = $GameArgs
    # several copies: side by side, so that one window does not cover the other (screenshotJPEG reads the screen area of its window:
    # with overlapping windows the host's screenshots showed the partner's picture, runs p2-p3)
    # (screenshots come from the back buffer now, r_screenshotBackBuffer 1, so -PairMode 1600x900 -PairStep 320 may overlap them for
    # report-size frames; 960x540 is not a mode of the game's list and renders at 640x480)
    if ($Dirs.Count -gt 1) { $args = $args -replace 'r_mode \S+', "r_mode $PairMode"; $args += " +set vid_xpos $($i * $PairStep) +set vid_ypos 40" }
    $p = Start-Process -FilePath $exe -ArgumentList $args -WorkingDirectory $Dir -PassThru
    $launched += $p
    $ownPids[[int]$p.Id] = $true
    "[$Tag] started pid $($p.Id) in $Dir at $((Get-Date).ToString('HH:mm:ss.fff')): $args"
}
$deadline = $start.AddSeconds($Timeout)
while ((Get-Date) -lt $deadline) {
    Start-Sleep -Milliseconds 200
    Stop-Foreign
    foreach ($p in $launched) { if (-not $p.HasExited) { $answered = [CoopDlg]::AnswerNo([uint32]$p.Id); if ($answered) { "[$Tag] pid $($p.Id): answered No to the game's '$answered' box" } } }
    if (@($launched | Where-Object { -not $_.HasExited }).Count -eq 0) { break }
}
$left = @($launched | Where-Object { -not $_.HasExited })
if ($left.Count) { "[$Tag] timeout after $Timeout s, killing $($left.Id -join ',')"; $left | Stop-Process -Force; $left | Wait-Process -Timeout 20 -ErrorAction SilentlyContinue }
else { "[$Tag] all exited after $([int]((Get-Date) - $start).TotalSeconds) s; codes: $(($launched | ForEach-Object { $_.ExitCode }) -join ',')" }
$until = (Get-Date).AddSeconds(5)
while ((Get-Date) -lt $until) { Start-Sleep -Milliseconds 200; Stop-Foreign }
$touched = Get-ChildItem -Force -Recurse -File $RealInstall -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $start.AddSeconds(-2) }
if ($touched) { "[$Tag] !!! REAL INSTALL TOUCHED:"; $touched | ForEach-Object { "  $($_.FullName) $($_.Length)" } }
else { "[$Tag] real install untouched" }
foreach ($Dir in $Dirs) { Get-ChildItem (Join-Path $Dir 'iw3sp_data/minidumps') -Filter *.dmp -ErrorAction SilentlyContinue | ForEach-Object { "[$Tag] CRASH DUMP $($_.FullName)" } }
# script runtime errors of this run (developer 1 stops the game at the first one): the line after the banner names the error
foreach ($Dir in $Dirs) {
    $con = Join-Path $Dir 'iw3sp_data/console.log'
    if ((Test-Path $con) -and (Get-Item $con).LastWriteTime -ge $start) {
        Select-String -Path $con -Pattern 'script runtime error|script compile error' -Context 0,2 -ErrorAction SilentlyContinue | ForEach-Object { "[$Tag] SCRIPT ERROR in ${Dir}: $($_.Context.PostContext -join ' ')" }
    }
}
