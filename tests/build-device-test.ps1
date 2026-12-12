# Build only. Run ./device_render on Android beside a copy of assets/glyphs.bin.
param([string]$Ndk = $env:ANDROID_NDK_HOME)
$ErrorActionPreference = 'Stop'
$native = Split-Path $PSScriptRoot -Parent
& "$native/fonts.ps1"
if (!$Ndk) {
    $Ndk = [IO.Path]::GetFullPath("$native/../.tools/native/android-ndk-r27d")
    if (!(Test-Path $Ndk)) { $Ndk = [IO.Path]::GetFullPath("$native/.tools/native/android-ndk-r27d") }
}
$compiler = "$Ndk/toolchains/llvm/prebuilt/windows-x86_64/bin/clang++.exe"
$src = Join-Path $native 'src'
$out = Join-Path $native 'build'
$null = New-Item -ItemType Directory -Force -Path $out
$exe = Join-Path $out 'device_render'
$files = Get-ChildItem -LiteralPath $src -Filter '*.cpp' -File |
    Where-Object { $_.BaseName -notin 'anchors','audio','depth','main','room' } |
    ForEach-Object FullName
& $compiler --target=aarch64-linux-android29 -std=c++17 -O2 -Wall -Wextra -fPIE -pie -static-libstdc++ "-I$src" "-I$out" `
    "$PSScriptRoot/device_render.cpp" @files '-Wl,--wrap=AAssetManager_open' '-Wl,--wrap=AAsset_read' `
    '-Wl,--wrap=AAsset_close' '-Wl,-z,max-page-size=16384' '-Wl,--no-undefined' -llog -lEGL -lGLESv3 -lm -o $exe
if ($LASTEXITCODE -ne 0) { throw "Android renderer test build failed ($LASTEXITCODE)" }
Get-Item $exe | Select-Object FullName,Length
