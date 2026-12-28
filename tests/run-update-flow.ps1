param(
    [Parameter(Mandatory)][string]$TestExe,
    [Parameter(Mandatory)][string]$PayloadExe,
    [Parameter(Mandatory)][string]$OutputDirectory
)
$ErrorActionPreference = 'Stop'
$TestExe = (Resolve-Path -LiteralPath $TestExe).Path
$PayloadExe = (Resolve-Path -LiteralPath $PayloadExe).Path
$root = Join-Path $OutputDirectory ('update-qa-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $root -Force | Out-Null
$compat = $env:__COMPAT_LAYER
function FileDigest([string]$Path) {
    $hash = [Security.Cryptography.SHA256]::Create()
    $file = [IO.File]::OpenRead($Path)
    try { return [Convert]::ToBase64String($hash.ComputeHash($file)) }
    finally { $file.Dispose(); $hash.Dispose() }
}
try {
    $env:__COMPAT_LAYER = 'RunAsInvoker'
    foreach ($mode in @('flow', 'install', 'exit-install')) {
        $dir = Join-Path $root $mode
        # Exercise a space and non-ASCII characters, including on Windows PowerShell 5.1.
        if ($mode -eq 'exit-install') { $dir += ' ' + [char]0x5347 + [char]0x7ea7 }
        New-Item -ItemType Directory -Path $dir | Out-Null
        $exe = Join-Path $dir 'update-flow.exe'
        $payload = Join-Path $dir 'next.bin'
        Copy-Item -LiteralPath $TestExe -Destination $exe
        Copy-Item -LiteralPath $PayloadExe -Destination $payload
        # PE overlays are valid; padding makes intermediate progress observable.
        $stream = [IO.File]::OpenWrite($payload)
        try { if ($stream.Length -lt 524288) { $stream.SetLength(524288) } } finally { $stream.Dispose() }
        $ini = Join-Path $dir 'color-picker.ini'
        Set-Content -LiteralPath $ini -Encoding unicode "[sentinel]`r`nkeep=portable-settings"
        New-Item -ItemType Directory -Path (Join-Path $dir '_au_tmp') | Out-Null
        Set-Content -LiteralPath (Join-Path $dir '_au_tmp/unrelated.txt') 'keep'
        if ($mode -eq 'flow') { & $exe $dir } else { & $exe $dir "--$mode" --startup }
        if ($LASTEXITCODE -ne 0) { throw "$mode integration checks failed: $LASTEXITCODE" }
        if ($mode -ne 'flow') {
            $deadline = [DateTime]::UtcNow.AddSeconds(10)
            $restart = Join-Path $dir 'restarted.txt'
            $cleanup = Join-Path $dir 'cleanup-only.txt'
            $next = Join-Path $dir 'next-launch.txt'
            $marker = if ($mode -eq 'install') { $restart } else { $cleanup }
            while (!(Test-Path -LiteralPath $marker) -and [DateTime]::UtcNow -lt $deadline) {
                Start-Sleep -Milliseconds 100
            }
            if (!(Test-Path -LiteralPath $marker)) { throw "Missing $mode completion marker: $marker" }
            if ((FileDigest $exe) -ne (FileDigest $payload)) {
                throw 'Installed EXE differs from the verified download'
            }
            if ((Test-Path -LiteralPath ($exe + '.old')) -or (Test-Path -LiteralPath ($exe + '.autmp'))) {
                throw 'Update left temporary files'
            }
            if (Test-Path -LiteralPath $next) { throw 'Unexpected normal launch during installation' }
            if ($mode -eq 'exit-install') {
                if (Test-Path -LiteralPath $restart) { throw 'Exit installation restarted the UI' }
                Push-Location -LiteralPath $dir
                try { & $exe } finally { Pop-Location }
                if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $next)) {
                    throw 'Next normal launch did not run the installed version'
                }
                Write-Output 'PASS exit installation, cleanup without UI restart, and next normal launch'
            } else {
                if (Test-Path -LiteralPath $cleanup) { throw 'Manual restart unexpectedly used cleanup mode' }
                Write-Output 'PASS real EXE replacement, restart, predecessor wait, and cleanup'
            }
        }
        if ((Get-Content -Raw -LiteralPath $ini) -notmatch 'keep=portable-settings') { throw 'INI was not preserved' }
        if ((Get-Content -LiteralPath (Join-Path $dir '_au_tmp/unrelated.txt')) -ne 'keep') { throw 'Unrelated folder changed' }
        Write-Output 'PASS portable INI and unrelated files preserved'
    }
    Write-Output "Screenshots and logs: $root"
} finally {
    $env:__COMPAT_LAYER = $compat
}
