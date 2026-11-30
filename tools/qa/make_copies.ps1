param(
    [Parameter(Mandatory = $true)][string]$IW3SPMod,  # folder with the unpacked IW3SP-MOD v4.1.5 release (iw3sp_mod.exe, game.dll, iw3sp_data)
    [string]$Install = $(if ($env:COD4_INSTALL) { $env:COD4_INSTALL } else { 'D:\SteamLibrary\steamapps\common\Call of Duty 4' }),
    [string]$TestRoot = $(if ($env:COD4COOP_TESTROOT) { $env:COD4COOP_TESTROOT } else { 'D:\coop-test' }),
    [string[]]$Names = @('cod4-a', 'cod4-b')
)
# Make CoD4 test copies (about 6.6 GB each) from your Steam install (only read) + the IW3SP-MOD v4.1.5 files:
#   powershell -ExecutionPolicy Bypass -File tools\qa\make_copies.ps1 -IW3SPMod <unpacked IW3SP-MOD folder>
# iw3sp.exe / iw3mp.exe are NOT copied: the SteamStub exe would make Steam start your real install. Then deploy the mod into
# the copies with tools/qa/deploy.sh.
$ErrorActionPreference = 'Stop'
if (-not (Test-Path (Join-Path $Install 'zone'))) { throw "no CoD4 install at '$Install' (set -Install or COD4_INSTALL)" }
if (-not (Test-Path (Join-Path $IW3SPMod 'iw3sp_mod.exe'))) { throw "no iw3sp_mod.exe in '$IW3SPMod'" }
foreach ($name in $Names) {
    $dst = Join-Path $TestRoot $name
    robocopy $Install $dst /E /COPY:DAT /R:1 /W:1 /NP /NFL /NDL /XF iw3sp.exe iw3mp.exe /XD PB players | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy $name failed: $LASTEXITCODE" }
    robocopy $IW3SPMod $dst /E /COPY:DAT /R:1 /W:1 /NP /NFL /NDL | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy mod $name failed: $LASTEXITCODE" }
    # a player profile, else "Can't load a map without a player profile selected" (Com_SetInitialPlayerProfile reads players/profiles/active.txt)
    New-Item -ItemType Directory -Force (Join-Path $dst 'players/profiles/coop') | Out-Null
    Set-Content -NoNewline -Encoding ascii (Join-Path $dst 'players/profiles/active.txt') 'coop'
    "$name done"
}
