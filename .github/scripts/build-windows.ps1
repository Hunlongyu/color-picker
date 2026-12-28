param(
    [Parameter(Mandatory)][ValidateSet('x64', 'arm64')][string]$Arch
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$targets = @('color-picker')
if ($Arch -eq 'x64') {
    $url = 'https://github.com/brechtsanders/winlibs_mingw/releases/download/16.2.0posix-14.0.0-ucrt-r1/winlibs-x86_64-posix-seh-gcc-16.2.0-mingw-w64ucrt-14.0.0-r1.7z'
    $sha256 = '9714f9e55905000ec2a066ae033abdfe8c93083a925e3fe015d3c7cc4bb1c918'
    $archive = "$env:RUNNER_TEMP/winlibs.7z"
    $bin = "$env:RUNNER_TEMP/mingw64/bin"
    $cc = 'gcc.exe'
    $rc = 'windres.exe'
    $tests = 'ON'
    $targets += 'picker-flow', 'startup-flow', 'update-flow', 'update-payload'
} else {
    $url = 'https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-aarch64.zip'
    $sha256 = '229e7ee3a76c1a8a1814691508bbd1671976262f7b63b9c260aeac3bad047bc6'
    $archive = "$env:RUNNER_TEMP/llvm-mingw.zip"
    $bin = "$env:RUNNER_TEMP/llvm-mingw-20261215-ucrt-aarch64/bin"
    $cc = 'aarch64-w64-mingw32-clang.exe'
    $rc = 'aarch64-w64-mingw32-windres.exe'
    # The offline HTTP mocks use GNU ld --wrap.
    $tests = 'OFF'
}

curl.exe -fsSL --retry 3 -o $archive $url
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $sha256) {
    throw "Toolchain checksum mismatch for $Arch"
}
if ($Arch -eq 'x64') {
    7z x $archive "-o$env:RUNNER_TEMP" -y -bso0
} else {
    tar.exe -xf $archive -C $env:RUNNER_TEMP
}
# Use the runner's CMake and its Windows trust store. WinLibs bundles a
# different CMake without a CA bundle for HTTPS FetchContent downloads.
$cmake = (Get-Command cmake.exe -CommandType Application | Select-Object -First 1).Source
$env:PATH = "$bin;$env:PATH"
$bin = $bin.Replace('\', '/')
& $cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release @(
    "-DCMAKE_C_COMPILER=$bin/$cc"
    "-DCMAKE_RC_COMPILER=$bin/$rc"
    "-DCOLOR_PICKER_BUILD_TESTS=$tests"
)
& $cmake --build build --parallel 4 --target @targets
