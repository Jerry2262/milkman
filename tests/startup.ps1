# Exercise the packaged EXE on a Windows desktop. No real credentials or API calls.
param([string]$Exe = "$env:LOCALAPPDATA\Milkman\Milkman.exe", [int]$Runs = 1, [switch]$Baseline, [string]$Shots)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class PeekTest {
    [DllImport("user32")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr value);
    [DllImport("user32")] public static extern uint GetDpiForWindow(IntPtr hwnd);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr hwnd, out Rect r);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr hwnd, out int pid);
    delegate bool Callback(IntPtr hwnd, IntPtr param);
    [DllImport("user32")] static extern bool EnumWindows(Callback callback, IntPtr param);
    public struct Rect { public int Left, Top, Right, Bottom; public IntPtr Handle; }
    public static Rect Window(int id) {
        Rect result = new Rect();
        int windows = 0;
        EnumWindows((h, param) => {
            int pid; Rect r;
            GetWindowThreadProcessId(h, out pid);
            if (pid == id && IsWindowVisible(h) && GetWindowRect(h, out r) && r.Right-r.Left > 120) {
                windows++;
                result = r; result.Handle = h;
            }
            return true;
        }, IntPtr.Zero);
        // During the handoff the new form may be visible just before the strip closes.
        return windows == 1 ? result : new Rect();
    }
}
'@
[void][PeekTest]::SetThreadDpiAwarenessContext([IntPtr](-4))
$screen = [Windows.Forms.Screen]::AllScreens | Sort-Object {$_.Bounds.Top} | Select-Object -First 1
$top = $screen.Bounds.Top
$cursor = [Windows.Forms.Cursor]::Position
$previous = $env:MILKMAN_DATA_DIR
$dir = Join-Path $env:TEMP ('milkman-start-' + [guid]::NewGuid().ToString('N'))
$cfg = Join-Path $dir 'config.json'
$config = [ordered]@{ OpenCodeAccounts=@(); ChatGptAuthPath="$dir\no-cli"; DshCredentialsPath="$dir\no-dsh";
                     Docked=$true; Monitor=$screen.DeviceName; OffsetX=112; OffsetY=0 }
function Launch {
    $script:proc = Start-Process -FilePath $Exe -PassThru
    if (!$proc.WaitForInputIdle(10000) -or $proc.WaitForExit(550)) { throw 'Startup failed' }
    $proc.Refresh()
    $r = [PeekTest]::Window($proc.Id)
    if (!$r.Handle.ToInt64()) {throw 'Missing window'}
    return $r
}
function Stop-Test {
    if ($proc -and !$proc.HasExited) { $proc.Kill(); $proc.WaitForExit() }
    if ($proc) { $proc.Dispose(); $script:proc=$null }
}
function Save-Peek($rect, $name) {
    $w = $rect.Right-$rect.Left
    $bmp = [Drawing.Bitmap]::new($w, 5)
    $g = [Drawing.Graphics]::FromImage($bmp)
    try {
        $g.CopyFromScreen($rect.Left, $top, 0, 0, $bmp.Size)
        $bmp.Save((Join-Path $Shots "$name.png"), [Drawing.Imaging.ImageFormat]::Png)
        $inset = [int]($w / 32)
        return ($bmp.GetPixel(0,3).R -lt 60 -and $bmp.GetPixel(($w-1),3).R -lt 60 -and
                $bmp.GetPixel($inset,3).R -gt 120 -and $bmp.GetPixel(($w-1-$inset),3).R -gt 120)
    } finally { $g.Dispose(); $bmp.Dispose() }
}
function Wait-Position([bool]$open) {
    $t = [Diagnostics.Stopwatch]::StartNew()
    do {
        $r = [PeekTest]::Window($proc.Id)
        if ($r.Bottom-$r.Top -gt 5 -and (($open -and $r.Top -eq $top) -or (!$open -and $r.Bottom -eq $top+5))) {return $r}
        if ($proc.WaitForExit(25)) {throw "Unexpected exit: $($proc.ExitCode)"}
    } while ($t.ElapsedMilliseconds -lt 6000)
    throw "Window did not reach open=$open; top=$($r.Top) bottom=$($r.Bottom)"
}
try {
    [void](New-Item -ItemType Directory -Path $dir)
    $env:MILKMAN_DATA_DIR = $dir
    [IO.File]::WriteAllText($cfg, ($config | ConvertTo-Json), [Text.UTF8Encoding]::new($false))
    $away = [Drawing.Point]::new($screen.Bounds.Left+50, $top+300)
    [Windows.Forms.Cursor]::Position = $away
    if ($Shots) {
        # Capture the composited desktop: PrintWindow omits system corner clipping.
        [void](New-Item -ItemType Directory -Force -Path $Shots)
        $back = [Windows.Forms.Form]::new()
        $back.FormBorderStyle = 'None'; $back.StartPosition = 'Manual'; $back.BackColor = 'Black'
        $back.Bounds = [Drawing.Rectangle]::new($screen.WorkingArea.Left+80, $top, 1100, 24)
        $back.ShowInTaskbar = $false; $back.TopMost = $true; $back.Show(); $back.Refresh()
    }
    $cpu = @(); $ws = @()
    for ($i=0; $i -lt $Runs; $i++) {
        $r = Launch
        $cpu += $proc.TotalProcessorTime.TotalMilliseconds
        $ws += $proc.WorkingSet64
        $modules = @($proc.Modules.ModuleName)
        $io = Get-CimInstance Win32_Process -Filter "ProcessId=$($proc.Id)"
        $width = [Math]::Round(520 * [PeekTest]::GetDpiForWindow($r.Handle) / 144)
        if ($r.Bottom -ne $top+5 -or $r.Left -ne $screen.WorkingArea.Left+112 -or $r.Right-$r.Left -ne $width) {throw 'Wrong peek geometry'}
        if (!$Baseline -and ($r.Top -ne $top -or ($modules -match '^(clr|mscoree|gdiplus|System.Windows.Forms.*)\.dll$'))) {throw 'Full framework loaded before hover'}
        if ($i -lt $Runs-1) {Stop-Test}
    }
    $mid=[int][math]::Floor($Runs/2)
    'Runs={0} CPUmedianMs={1} WSmedianKiB={2} LastProcessReadKiB={3} Modules={4} CLR={5}' -f $Runs, @($cpu|Sort-Object)[$mid], (@($ws|Sort-Object)[$mid]/1KB), ($io.ReadTransferCount/1KB), $modules.Count, ($modules -contains 'clr.dll')
    if ($Baseline) {return}
    if ($Shots) { $rounded = Save-Peek $r 'startup' }
    $watch=[Diagnostics.Stopwatch]::StartNew()
    [Windows.Forms.Cursor]::Position = [Drawing.Point]::new($r.Left+80, $top+2)
    $opened = Wait-Position $true
    $proc.Refresh()
    if ($opened.Left -ne $r.Left -or $opened.Right -ne $r.Right -or $proc.Modules.ModuleName -notcontains 'clr.dll') {throw 'Handoff failed'}
    "Expanded in $($watch.ElapsedMilliseconds) ms (including animation)"
    [Windows.Forms.Cursor]::Position = $away
    $closed = Wait-Position $false
    if ($Shots) {
        [void]$proc.WaitForExit(100)
        $reference = Save-Peek $closed 'collapsed'
        "Rounded: startup=$rounded collapsed=$reference"
        if (!$rounded) {throw 'Square corners before first hover'}
    }
    Stop-Test
    $config.Docked=$false; $config.OffsetY=80
    [IO.File]::WriteAllText($cfg, ($config | ConvertTo-Json -Compress), [Text.UTF8Encoding]::new($true))
    $r = Launch
    if ($r.Top -ne $screen.WorkingArea.Top+80 -or $r.Bottom-$r.Top -le 5) {throw 'Undocked startup failed'}
    Stop-Test
    $config.Docked=$true; $config.Monitor='MissingDisplay'
    [IO.File]::WriteAllText($cfg, ($config | ConvertTo-Json), [Text.UTF8Encoding]::new($false))
    $r = Launch
    if ($r.Bottom-$r.Top -le 5 -or $proc.Modules.ModuleName -notcontains 'clr.dll') {throw 'Missing display fallback failed'}
    'PASS peek, handoff, collapse, undocked startup, missing monitor'
} finally {
    Stop-Test
    if ($back) { $back.Dispose() }
    [Windows.Forms.Cursor]::Position = $cursor
    $env:MILKMAN_DATA_DIR = $previous
    if ((Split-Path -Parent $dir) -eq $env:TEMP -and (Split-Path -Leaf $dir) -match '^milkman-start-[0-9a-f]{32}$') {
        Remove-Item -LiteralPath $dir -Recurse -Force
    }
}
