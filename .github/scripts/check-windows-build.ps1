# Run with pwsh on the Windows runner for the release architecture.
param(
    [Parameter(Mandatory)][string]$Path,
    [Parameter(Mandatory)][ValidateSet('x64', 'arm64')][string]$Arch,
    [Parameter(Mandatory)][ValidatePattern('^\d+\.\d+\.\d+$')][string]$Version
)
$ErrorActionPreference = 'Stop'
$Arch = $Arch.ToLowerInvariant()
$native = [Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString()
if (!$IsWindows -or $native -ine $Arch) { throw "Expected native Windows $Arch, got $native" }

$file = Get-Item -LiteralPath $Path
$name = "color-picker-$Arch.exe"
$expected = @{ x64 = 'Amd64'; arm64 = 'Arm64' }[$Arch]
$pe = [Reflection.PortableExecutable.PEReader]::new($file.OpenRead())
try {
    $machine = $pe.PEHeaders.CoffHeader.Machine.ToString()
    if ($machine -ne $expected) { throw "Expected PE Machine $expected, got $machine" }
} finally { $pe.Dispose() }

$info = [Diagnostics.FileVersionInfo]::GetVersionInfo($file.FullName)
$fixed = ($info.FileMajorPart, $info.FileMinorPart, $info.FileBuildPart, $info.FilePrivatePart) -join '.'
if ($fixed -ne "$Version.0" -or $info.FileVersion -ne $Version -or $info.OriginalFilename -cne $name) {
    throw "Unexpected version resource: $fixed, $($info.FileVersion), $($info.OriginalFilename)"
}
Write-Output "PASS $machine $name $Version"

Add-Type -Namespace Picker -Name Window -MemberDefinition @'
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern IntPtr FindWindow(string className, string title);
    [DllImport("user32.dll")]
    static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
    [DllImport("user32.dll")]
    static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32.dll")]
    static extern bool GetClientRect(IntPtr hwnd, out RECT rect);
    public struct RECT { public int left, top, right, bottom; }
    [DllImport("user32.dll")]
    static extern IntPtr SendMessageTimeoutW(IntPtr hwnd, uint msg, IntPtr w, IntPtr l,
                                            uint flags, uint timeout, out UIntPtr result);
    [DllImport("user32.dll")]
    public static extern bool PostMessageW(IntPtr hwnd, uint msg, IntPtr w, IntPtr l);
    public static IntPtr Panel(int pid) {
        IntPtr hwnd = FindWindow("Hunlongyu.ColorPicker.Panel", null);
        uint owner;
        if (hwnd == IntPtr.Zero || GetWindowThreadProcessId(hwnd, out owner) == 0) return IntPtr.Zero;
        if (owner != pid) throw new InvalidOperationException("Another Color Picker instance owns the panel");
        return IsWindowVisible(hwnd) ? hwnd : IntPtr.Zero;
    }
    public static int Height(IntPtr hwnd) {
        RECT r;
        if (!GetClientRect(hwnd, out r) || r.bottom <= 0) throw new InvalidOperationException("Invalid panel");
        return r.bottom;
    }
    public static void Send(IntPtr hwnd, uint msg, int command) {
        UIntPtr result;
        if (SendMessageTimeoutW(hwnd, msg, (IntPtr)command, IntPtr.Zero, 3, 5000, out result) == IntPtr.Zero)
            throw new InvalidOperationException("Panel did not respond to message " + msg);
    }
'@

# Startup is a per-user Run value, not an INI option. Never change an existing entry.
function Assert-StartupDisabled {
    $key = 'HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Run'
    if ($null -ne [Microsoft.Win32.Registry]::GetValue($key, 'Hunlongyu.ColorPicker', $null)) {
        throw 'Color Picker startup entry exists on the runner'
    }
}
Assert-StartupDisabled
$dir = [IO.Directory]::CreateTempSubdirectory('color-picker-').FullName
$exe = Join-Path $dir $name
$ini = Join-Path $dir 'color-picker.ini'
$process = $null
try {
    Copy-Item -LiteralPath $file.FullName -Destination $exe
    Set-Content -LiteralPath $ini -Encoding ascii -Value @(
        '[settings]', 'autoUpdate=0', 'silentUpdate=0', 'closeToTray=0', 'shortcut=Ctrl+Shift+F23'
    )
    $process = Start-Process -FilePath $exe -WorkingDirectory $dir -WindowStyle Normal -PassThru
    $deadline = [DateTime]::UtcNow.AddSeconds(20)
    do {
        if ($process.HasExited) { throw "Exited before showing the panel ($($process.ExitCode))" }
        $hwnd = [Picker.Window]::Panel($process.Id)
        if ($hwnd -ne [IntPtr]::Zero) { break }
        Start-Sleep -Milliseconds 100
    } while ([DateTime]::UtcNow -lt $deadline)
    if ($hwnd -eq [IntPtr]::Zero) { throw 'Timed out waiting for the visible picker panel' }

    [Picker.Window]::Send($hwnd, 0, 0) # WM_NULL
    $height = [Picker.Window]::Height($hwnd)
    # MSG_PANEL_ACTION (WM_APP + 5), MENU = 1. No system input or screen coordinates.
    [Picker.Window]::Send($hwnd, 0x8005, 1)
    if ([Picker.Window]::Height($hwnd) -le $height) { throw 'Settings did not open' }
    [Picker.Window]::Send($hwnd, 0x10, 0) # WM_CLOSE returns from settings
    if ([Picker.Window]::Panel($process.Id) -ne $hwnd -or [Picker.Window]::Height($hwnd) -ne $height) {
        throw 'Closing settings did not restore the main panel'
    }
    # Let the normal message loop handle the final WM_CLOSE and destroy its HWND.
    if (![Picker.Window]::PostMessageW($hwnd, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)) {
        throw 'Could not post WM_CLOSE to the main panel'
    }
    if (!$process.WaitForExit(10000)) { throw 'Timed out waiting for normal exit' }
    if ($process.ExitCode -ne 0) { throw "Unexpected exit code $($process.ExitCode)" }
    Assert-StartupDisabled
    Write-Output 'PASS visible panel, settings, return to panel and normal exit'
} finally {
    if ($process) {
        if (!$process.HasExited) { $process.Kill(); $process.WaitForExit() }
        $process.Dispose()
    }
    [IO.File]::Delete($ini)
    [IO.File]::Delete($exe)
    [IO.Directory]::Delete($dir)
}
