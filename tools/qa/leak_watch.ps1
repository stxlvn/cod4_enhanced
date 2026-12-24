# Samples the memory of the running game copies (iw3sp_mod.exe) every few seconds into a CSV: private bytes, working set, handles,
# threads, GDI and USER objects, one line per process (after MW2 Enhanced's tools/leak_watch.ps1).
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\qa\leak_watch.ps1 -Out leak.csv [-Seconds 300] [-Every 5]
# A leak is a staircase that does not come down again after a level load or a restart: run qa/leak_one.txt beside it. ASCII only.
param([string]$Out = 'leak.csv', [int]$Seconds = 300, [int]$Every = 5, [string]$Name = 'iw3sp_mod')
Add-Type -TypeDefinition 'using System;using System.Runtime.InteropServices;public class Gui{[DllImport("user32.dll")]public static extern uint GetGuiResources(IntPtr h,uint f);}'
't,pid,private_mb,ws_mb,handles,threads,gdi,user' | Out-File -Encoding ascii $Out
$t0 = Get-Date
$seen = $false
while (((Get-Date) - $t0).TotalSeconds -lt $Seconds) {
    $all = @(Get-Process $Name -ErrorAction SilentlyContinue)
    if ($seen -and $all.Count -eq 0) { break }  # (the test is over)
    foreach ($p in $all) {
        $seen = $true
        [string]::Format([Globalization.CultureInfo]::InvariantCulture, '{0:F0},{1},{2:F1},{3:F1},{4},{5},{6},{7}', ((Get-Date) - $t0).TotalSeconds,
            $p.Id, ($p.PrivateMemorySize64 / 1MB), ($p.WorkingSet64 / 1MB), $p.HandleCount, $p.Threads.Count,
            [Gui]::GetGuiResources($p.Handle, 0), [Gui]::GetGuiResources($p.Handle, 1)) | Out-File -Encoding ascii -Append $Out
    }
    Start-Sleep -Seconds $Every
}
