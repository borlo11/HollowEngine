<#
.SYNOPSIS
  Drives a running HollowGame.exe with real keyboard and mouse input and checks that it reacts.

.DESCRIPTION
  Starts the game, then sends genuine input through SendInput (scan codes, as the keyboard driver
  would) and captures the window with PrintWindow after each action. It checks, with the numbers it
  prints:
    * W / S / A / D / Space / Ctrl move the camera, and the opposite key brings the picture back;
    * relative mouse movement turns the camera, and the pitch stops at its limit;
    * resizing the window keeps rendering at the new size;
    * minimizing and restoring keeps the game alive and rendering;
    * losing focus (another window of this script takes it while W is held) stops the camera, and
      regaining it does not make the camera jump or keep moving;
    * Escape ends the game by itself with exit code 0.
  Nothing is ever sent unless the game's own window is the foreground window at that instant; if
  something else has the foreground, the script stops instead of typing into it. The mouse is captured
  by the game (relative mode) while it runs: do not touch the mouse or keyboard during the ~1 minute
  of the test.

  With the camera looking at nothing but the ground the picture is exactly stable while idle (0.0 %
  of the pixels change), so a real camera movement shows as at least 4 % of the pixels changed. A key
  held "for 0.5 s" is timed by the operating system, so the opposite key lands within a few
  centimetres of the start rather than exactly on it; an "undone" movement is therefore required to
  leave the picture clearly closer to the starting one (under 75 % of the moved difference and under
  15 %) rather than identical. Every measured value is printed so a reader can judge them.

.PARAMETER Exe       Path of HollowGame.exe.

  Since 0.12 the demo's falling bodies restart every 8 s, which would change the picture on its own
  and confuse every "the picture is back where it was" comparison. The script therefore starts by
  turning the camera around (a half turn of the mouse) so that the bodies are behind it, and does all
  camera checks looking at the empty ground and the horizon, where nothing but the camera changes.
  (The physics itself is checked by the automatic tests and by separate captures.)
.PARAMETER OutPrefix Prefix of the files written (PNG captures and the stderr log).
#>
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [Parameter(Mandatory = $true)][string]$OutPrefix
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @"
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO.MemoryMappedFiles;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

public static class Win {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] struct MOUSEINPUT { public int dx, dy; public uint mouseData, dwFlags, time; public IntPtr dwExtraInfo; }
    [StructLayout(LayoutKind.Sequential)] struct KEYBDINPUT { public ushort wVk, wScan; public uint dwFlags, time; public IntPtr dwExtraInfo; }
    [StructLayout(LayoutKind.Explicit)] struct InputUnion { [FieldOffset(0)] public MOUSEINPUT mi; [FieldOffset(0)] public KEYBDINPUT ki; }
    [StructLayout(LayoutKind.Sequential)] struct INPUT { public uint type; public InputUnion u; }

    [DllImport("user32.dll", SetLastError = true)] static extern uint SendInput(uint n, INPUT[] inputs, int size);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("kernel32.dll", CharSet = CharSet.Ansi)] public static extern void OutputDebugStringA(string text);

    public static uint ForegroundPid() {
        uint pid; GetWindowThreadProcessId(GetForegroundWindow(), out pid); return pid;
    }

    public static void Key(ushort scan, bool down) {
        INPUT[] input = new INPUT[1];
        input[0].type = 1; // INPUT_KEYBOARD
        input[0].u.ki.wScan = scan;
        input[0].u.ki.dwFlags = 0x0008 /* KEYEVENTF_SCANCODE */ | (down ? 0u : 0x0002u /* KEYUP */);
        if (SendInput(1, input, Marshal.SizeOf(typeof(INPUT))) != 1) throw new Exception("SendInput(key) failed: " + Marshal.GetLastWin32Error());
    }

    public static void MouseMove(int dx, int dy) {
        INPUT[] input = new INPUT[1];
        input[0].type = 0; // INPUT_MOUSE
        input[0].u.mi.dx = dx; input[0].u.mi.dy = dy;
        input[0].u.mi.dwFlags = 0x0001; // MOUSEEVENTF_MOVE (relative)
        if (SendInput(1, input, Marshal.SizeOf(typeof(INPUT))) != 1) throw new Exception("SendInput(mouse) failed: " + Marshal.GetLastWin32Error());
    }

    public static Bitmap Capture(IntPtr h) {
        RECT r; GetWindowRect(h, out r);
        Bitmap bitmap = new Bitmap(r.Right - r.Left, r.Bottom - r.Top);
        Graphics g = Graphics.FromImage(bitmap);
        IntPtr hdc = g.GetHdc();
        PrintWindow(h, hdc, 2);
        g.ReleaseHdc(hdc); g.Dispose();
        return bitmap;
    }

    // Fraction of sampled pixels (inside the window frame) whose largest channel difference exceeds 24,
    // and the mean absolute channel difference.
    public static double[] Compare(Bitmap a, Bitmap b) {
        int w = Math.Min(a.Width, b.Width), hgt = Math.Min(a.Height, b.Height);
        long changed = 0, total = 0; double sum = 0;
        for (int y = 40; y < hgt - 12; y += 2) {
            for (int x = 12; x < w - 12; x += 2) {
                Color p = a.GetPixel(x, y), q = b.GetPixel(x, y);
                int dr = Math.Abs(p.R - q.R), dg = Math.Abs(p.G - q.G), db = Math.Abs(p.B - q.B);
                sum += (dr + dg + db) / 3.0; total++;
                if (Math.Max(dr, Math.Max(dg, db)) > 24) changed++;
            }
        }
        return new double[] { (double)changed / Math.Max(1, total), sum / Math.Max(1, total) };
    }

    public static int DistinctColors(Bitmap bitmap) {
        HashSet<int> colors = new HashSet<int>();
        for (int y = 40; y < bitmap.Height - 12; y += 3)
            for (int x = 12; x < bitmap.Width - 12; x += 3) {
                Color c = bitmap.GetPixel(x, y);
                colors.Add(((c.R >> 4) << 8) | ((c.G >> 4) << 4) | (c.B >> 4));
            }
        return colors.Count;
    }
}

// Receives OutputDebugString text (DBWIN protocol): where the Direct3D debug layer writes.
public class DebugStringListener : IDisposable {
    private readonly EventWaitHandle bufferReady, dataReady;
    private readonly MemoryMappedFile section;
    private readonly MemoryMappedViewAccessor view;
    private readonly Thread thread;
    private volatile bool stop;
    public readonly List<string> Lines = new List<string>();
    public DebugStringListener() {
        bool created;
        bufferReady = new EventWaitHandle(false, EventResetMode.AutoReset, "DBWIN_BUFFER_READY", out created);
        dataReady = new EventWaitHandle(false, EventResetMode.AutoReset, "DBWIN_DATA_READY");
        section = MemoryMappedFile.CreateOrOpen("DBWIN_BUFFER", 4096);
        view = section.CreateViewAccessor(0, 4096);
        thread = new Thread(Run) { IsBackground = true };
        thread.Start();
    }
    private void Run() {
        while (!stop) {
            bufferReady.Set();
            if (!dataReady.WaitOne(200)) continue;
            uint pid = view.ReadUInt32(0);
            byte[] data = new byte[4092];
            view.ReadArray(4, data, 0, data.Length);
            int length = Array.IndexOf(data, (byte)0); if (length < 0) length = data.Length;
            lock (Lines) { Lines.Add(pid + "\t" + Encoding.Default.GetString(data, 0, length).TrimEnd('\r', '\n')); }
        }
    }
    public string[] Snapshot() { lock (Lines) { return Lines.ToArray(); } }
    public void Dispose() { stop = true; thread.Join(1000); view.Dispose(); section.Dispose(); bufferReady.Dispose(); dataReady.Dispose(); }
}
"@

[void][Win]::SetProcessDPIAware()
$exeFull = (Resolve-Path $Exe).Path
$errFile = "$OutPrefix-interactive-stderr.log"
Remove-Item $errFile -ErrorAction SilentlyContinue

# Scan codes (set 1) of the keys the game reads.
$KeyW = 0x11; $KeyA = 0x1E; $KeyS = 0x1F; $KeyD = 0x20; $KeySpace = 0x39; $KeyLCtrl = 0x1D; $KeyEsc = 0x01

$results = New-Object System.Collections.Generic.List[object]
function Check([string]$name, [bool]$ok, [string]$detail) {
    $results.Add([pscustomobject]@{ Name = $name; Ok = $ok; Detail = $detail })
    "{0,-5} {1}  ({2})" -f $(if ($ok) { 'PASS' } else { 'FAIL' }), $name, $detail
}

$listener = New-Object DebugStringListener
$process = $null
$helper = $null
try {
    $process = Start-Process -FilePath $exeFull -WorkingDirectory (Split-Path $exeFull) -RedirectStandardError $errFile -PassThru
    $null = $process.Handle
    $gamePid = [uint32]$process.Id
    "started pid=$gamePid exe=$exeFull"
    $hwnd = [IntPtr]::Zero
    for ($i = 0; $i -lt 100 -and $hwnd -eq [IntPtr]::Zero; $i++) {
        Start-Sleep -Milliseconds 100
        $process.Refresh()
        $hwnd = $process.MainWindowHandle
    }
    if ($hwnd -eq [IntPtr]::Zero) { throw "the game window did not appear" }
    Start-Sleep -Seconds 3

    function Assert-GameInForeground() {
        if ([Win]::ForegroundPid() -ne $gamePid) {
            throw "the game's window is not the foreground window (foreground pid $([Win]::ForegroundPid())); refusing to send input"
        }
    }
    function Press([int]$scan, [double]$seconds) {
        Assert-GameInForeground
        [Win]::Key([uint16]$scan, $true)
        Start-Sleep -Milliseconds ([int]($seconds * 1000))
        [Win]::Key([uint16]$scan, $false)
        Start-Sleep -Milliseconds 250
    }
    function Look([int]$dx, [int]$dy) {
        # Many small relative movements, like a real mouse, rather than one huge jump.
        $steps = [Math]::Max([Math]::Abs($dx), [Math]::Abs($dy)) / 10
        $steps = [int][Math]::Max(1, [Math]::Ceiling($steps))
        for ($i = 0; $i -lt $steps; $i++) {
            Assert-GameInForeground
            [Win]::MouseMove([int][Math]::Round($dx / $steps), [int][Math]::Round($dy / $steps))
            Start-Sleep -Milliseconds 8
        }
        Start-Sleep -Milliseconds 250
    }
    function Snap([string]$name) {
        $bitmap = [Win]::Capture($hwnd)
        $bitmap.Save("$OutPrefix-$name.png", [System.Drawing.Imaging.ImageFormat]::Png)
        return $bitmap
    }
    function Compare-Frames($a, $b) { return [Win]::Compare($a, $b) }
    function Fmt($d) { return ("{0:P1} of pixels changed, mean difference {1:F1}/255" -f $d[0], $d[1]) }

    Check 'game window is in the foreground at start' ([Win]::ForegroundPid() -eq $gamePid) "foreground pid $([Win]::ForegroundPid()), game pid $gamePid"
    $initial = Snap 'initial'
    $initialColors = [Win]::DistinctColors($initial)
    Check 'initial picture is rendered' ($initialColors -gt 40) "$initialColors distinct 12-bit colors"
    # A half turn of the mouse (pi / 0.0025 rad per pixel = about 1257 px): the demo is now behind the camera.
    Look 1257 0
    $turnedAway = Snap 'turned-away'
    $d = Compare-Frames $initial $turnedAway
    Check 'a half turn of the mouse changes the picture completely' ($d[0] -gt 0.20) (Fmt $d)
    $base = $turnedAway
    $baseColors = [Win]::DistinctColors($base)
    Check 'the empty ground and horizon are rendered' ($baseColors -gt 12) "$baseColors distinct 12-bit colors"
    $idle = Compare-Frames $base (Snap 'idle')
    Check 'looking away from the demo the picture is stable while idle' ($idle[0] -lt 0.02) (Fmt $idle)

    # --- keyboard -----------------------------------------------------------------------------
    Press $KeyW 0.5;   $forward = Snap 'forward'
    $dW = Compare-Frames $base $forward;     Check 'W moves the camera forward' ($dW[0] -gt 0.04) (Fmt $dW)
    Press $KeyS 0.5;   $back = Snap 'back'
    $d = Compare-Frames $base $back;        Check 'S brings it back to where it was' (($d[0] -lt ($dW[0] * 0.75)) -and ($d[0] -lt 0.15)) ('{0}; the moved picture was {1:P1}' -f (Fmt $d), $dW[0])
    Press $KeyD 0.5;   $right = Snap 'right'
    $dD = Compare-Frames $base $right;       Check 'D strafes right' ($dD[0] -gt 0.04) (Fmt $dD)
    Press $KeyA 0.5;   $left = Snap 'left'
    $d = Compare-Frames $base $left;        Check 'A strafes back' (($d[0] -lt ($dD[0] * 0.75)) -and ($d[0] -lt 0.15)) ('{0}; the moved picture was {1:P1}' -f (Fmt $d), $dD[0])
    Press $KeySpace 0.5; $up = Snap 'up'
    $dUp = Compare-Frames $base $up;          Check 'Space rises' ($dUp[0] -gt 0.04) (Fmt $dUp)
    Press $KeyLCtrl 0.5; $down = Snap 'down'
    $d = Compare-Frames $base $down;        Check 'Ctrl descends back' (($d[0] -lt ($dUp[0] * 0.75)) -and ($d[0] -lt 0.15)) ('{0}; the moved picture was {1:P1}' -f (Fmt $d), $dUp[0])

    # --- mouse --------------------------------------------------------------------------------
    Look 300 0;     $turned = Snap 'turned-right'
    $dTurn = Compare-Frames $base $turned;      Check 'mouse right turns the camera' ($dTurn[0] -gt 0.06) (Fmt $dTurn)
    Look -300 0;    $turnedBack = Snap 'turned-back'
    $d = Compare-Frames $base $turnedBack;  Check 'mouse left turns it back' (($d[0] -lt ($dTurn[0] * 0.75)) -and ($d[0] -lt 0.15)) ('{0}; the moved picture was {1:P1}' -f (Fmt $d), $dTurn[0])
    Look 0 -1500;   $pitch1 = Snap 'pitch-up-1'
    Look 0 -1500;   $pitch2 = Snap 'pitch-up-2'
    $d = Compare-Frames $pitch1 $pitch2;    Check 'pitch stops at its limit (more mouse movement changes nothing)' ($d[0] -lt 0.02) (Fmt $d)
    Look 0 3000;    $pitchDown = Snap 'pitch-down'
    $d = Compare-Frames $pitch2 $pitchDown; Check 'the camera can be pitched down again' ($d[0] -gt 0.20) (Fmt $d)
    Look 0 -616;    # from the downward limit (about -1.54 rad) back to the horizon: 616 px at 0.0025 rad/px

    # --- resize -------------------------------------------------------------------------------
    $rect = New-Object Win+RECT; [void][Win]::GetWindowRect($hwnd, [ref]$rect)
    $originalW = $rect.Right - $rect.Left; $originalH = $rect.Bottom - $rect.Top
    foreach ($size in @(@(900, 620), @(1500, 900), @($originalW, $originalH))) {
        [void][Win]::SetWindowPos($hwnd, [IntPtr]::Zero, $rect.Left, $rect.Top, $size[0], $size[1], 0x0014) # NOZORDER | NOACTIVATE
        Start-Sleep -Milliseconds 1200
        $shot = Snap "resized-$($size[0])x$($size[1])"
        $client = New-Object Win+RECT; [void][Win]::GetClientRect($hwnd, [ref]$client)
        $colors = [Win]::DistinctColors($shot)
        Check "resize to $($size[0])x$($size[1]) keeps rendering" ($shot.Width -eq $size[0] -and $shot.Height -eq $size[1] -and $colors -gt 12) "client $($client.Right)x$($client.Bottom), $colors distinct colors"
    }
    $process.Refresh()
    Check 'game still responding after resizing' $process.Responding ''

    # --- minimize / restore ---------------------------------------------------------------------
    [void][Win]::ShowWindow($hwnd, 6)  # SW_MINIMIZE
    Start-Sleep -Milliseconds 1500
    Check 'window is minimized' ([Win]::IsIconic($hwnd)) ''
    $process.Refresh()
    Check 'game alive and responding while minimized' ((-not $process.HasExited) -and $process.Responding) ''
    [void][Win]::ShowWindow($hwnd, 9)  # SW_RESTORE
    [void][Win]::SetForegroundWindow($hwnd)
    Start-Sleep -Milliseconds 1500
    $restored = Snap 'restored'
    Check 'restored window renders again' (-not [Win]::IsIconic($hwnd) -and [Win]::DistinctColors($restored) -gt 12) "$([Win]::DistinctColors($restored)) distinct colors"
    Check 'game window is the foreground window again' ([Win]::ForegroundPid() -eq $gamePid) "foreground pid $([Win]::ForegroundPid())"

    # --- focus loss and regain ------------------------------------------------------------------
    # W goes down while the game has focus; then a window of THIS script takes the focus while W is
    # still held. The game must stop moving (it releases its keys on focus loss). The key-up and
    # everything after goes to the helper window, never to another application.
    $helper = New-Object System.Windows.Forms.Form
    $helper.Text = 'Hollow focus test helper'; $helper.Width = 300; $helper.Height = 120
    $helper.StartPosition = 'Manual'; $helper.Location = New-Object System.Drawing.Point(20, 20)
    $helper.Show()
    Assert-GameInForeground
    [Win]::Key([uint16]$KeyW, $true)
    Start-Sleep -Milliseconds 300
    $helper.Activate(); [void][Win]::SetForegroundWindow($helper.Handle)
    Start-Sleep -Milliseconds 800
    $helperPid = [uint32][System.Diagnostics.Process]::GetCurrentProcess().Id
    Check 'focus moved away from the game' ([Win]::ForegroundPid() -eq $helperPid) "foreground pid $([Win]::ForegroundPid()), helper pid $helperPid"
    $lost1 = Snap 'unfocused-1'
    Start-Sleep -Milliseconds 600
    $lost2 = Snap 'unfocused-2'
    $d = Compare-Frames $lost1 $lost2
    Check 'camera stopped moving while W is held but focus is lost' ($d[0] -lt 0.02) (Fmt $d)
    if ([Win]::ForegroundPid() -eq $helperPid) { [Win]::Key([uint16]$KeyW, $false) } # release W (goes to the helper window)
    Start-Sleep -Milliseconds 200
    [void][Win]::SetForegroundWindow($hwnd)
    Start-Sleep -Milliseconds 1000
    Check 'focus is back on the game' ([Win]::ForegroundPid() -eq $gamePid) "foreground pid $([Win]::ForegroundPid())"
    $regained1 = Snap 'refocused-1'
    Start-Sleep -Milliseconds 600
    $regained2 = Snap 'refocused-2'
    $d = Compare-Frames $regained1 $regained2
    Check 'after regaining focus the camera does not move on its own' ($d[0] -lt 0.02) (Fmt $d)
    $d = Compare-Frames $lost2 $regained1
    Check 'and did not jump while focus changed' ($d[0] -lt 0.02) (Fmt $d)
    Press $KeyW 0.4; $afterRegain = Snap 'after-regain-forward'
    $d = Compare-Frames $regained2 $afterRegain
    Check 'keyboard works again after regaining focus' ($d[0] -gt 0.03) (Fmt $d)
    $helper.Close(); $helper.Dispose(); $helper = $null
    Start-Sleep -Milliseconds 500
    if ([Win]::ForegroundPid() -ne $gamePid) { [void][Win]::SetForegroundWindow($hwnd); Start-Sleep -Milliseconds 500 }

    # --- Escape ---------------------------------------------------------------------------------
    Press $KeyEsc 0.05
    $exited = $process.WaitForExit(8000)
    Check 'Escape ends the game by itself' $exited ''
    if ($exited) { Check 'exit code is 0' ($process.ExitCode -eq 0) "exit code $($process.ExitCode)" }
}
catch {
    "ABORTED: $($_.Exception.Message)"
    $results.Add([pscustomobject]@{ Name = 'script completed'; Ok = $false; Detail = $_.Exception.Message })
}
finally {
    if ($helper) { $helper.Close() }
    if ($process -and -not $process.HasExited) {
        "the game is still running; closing it politely"
        [void]$process.CloseMainWindow()
        if (-not $process.WaitForExit(8000)) { "it did not exit; terminating the process this script started"; $process.Kill() }
    }
    Start-Sleep -Milliseconds 400
    $lines = $listener.Snapshot()
    $listener.Dispose()
}

"--- OutputDebugString lines from the game (Direct3D debug layer and others):"
$mine = @($lines | Where-Object { $_.StartsWith("$gamePid`t") })
"count: $($mine.Count)"
$mine | Select-Object -First 20 | ForEach-Object { $_.Substring($_.IndexOf("`t") + 1) }
"--- engine log (warnings and errors only):"
$bad = @(Get-Content $errFile -ErrorAction SilentlyContinue | Where-Object { $_ -match '\[(WARN|ERROR)\]' })
"count: $($bad.Count)"
$bad | Select-Object -First 20
"--- last log lines:"
Get-Content $errFile -ErrorAction SilentlyContinue | Select-Object -Last 4
$failed = @($results | Where-Object { -not $_.Ok })
""
"summary: $(@($results | Where-Object { $_.Ok }).Count) passed, $($failed.Count) failed"
if ($failed.Count -gt 0 -or $bad.Count -gt 0) { exit 1 } else { exit 0 }
