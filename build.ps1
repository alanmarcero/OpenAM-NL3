$ErrorActionPreference = 'Stop'

$llvmBin = 'C:\Program Files\LLVM\bin'
$ninjaExe = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\Ninja-build.Ninja_*\ninja.exe" | Select-Object -First 1 -ExpandProperty FullName
$cmakeBin = 'C:\Program Files\CMake\bin'
$xwin = "$env:USERPROFILE\.xwin"

$env:PATH = "$llvmBin;$cmakeBin;$(Split-Path $ninjaExe);$env:PATH"
$env:CC = "$llvmBin\clang-cl.exe"
$env:CXX = "$llvmBin\clang-cl.exe"
$env:RC = "$llvmBin\llvm-rc.exe"
$env:INCLUDE = "$xwin\crt\include;$xwin\sdk\include\ucrt;$xwin\sdk\include\um;$xwin\sdk\include\shared;$xwin\sdk\include\winrt;$xwin\sdk\include\cppwinrt"
$env:LIB = "$xwin\crt\lib\x86_64;$xwin\sdk\lib\um\x86_64;$xwin\sdk\lib\ucrt\x86_64"

$juceDir = ''
foreach ($candidate in @(
    'C:/Users/Alan/Development/OpenAM-R2/build/_deps/juce-src',
    'C:/Users/Alan/Development/OpenAM-SP/build/_deps/juce-src',
    'C:/Users/Alan/Development/OpenAM-ATC1/build/_deps/juce-src'
)) {
    if (Test-Path "$candidate/CMakeLists.txt") {
        $juceDir = $candidate
        break
    }
}

$cmakeArgs = @(
    '-B', 'build',
    '-G', 'Ninja',
    '-DCMAKE_BUILD_TYPE=Release',
    "-DCMAKE_MAKE_PROGRAM=$ninjaExe",
    "-DCMAKE_C_COMPILER=$llvmBin/clang-cl.exe",
    "-DCMAKE_CXX_COMPILER=$llvmBin/clang-cl.exe",
    "-DCMAKE_RC_COMPILER=$llvmBin/llvm-rc.exe",
    "-DCMAKE_LINKER=$llvmBin/lld-link.exe",
    '-DCMAKE_SYSTEM_NAME=Windows',
    '-DOPENAMNL3_SNAPSHOT=ON'
)
if ($juceDir -ne '') {
    $cmakeArgs += "-DOPENAMNL3_JUCE_DIR=$juceDir"
}

if (-not (Test-Path 'build\build.ninja')) {
    & "$cmakeBin\cmake.exe" @cmakeArgs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
& "$cmakeBin\cmake.exe" --build build --config Release
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
