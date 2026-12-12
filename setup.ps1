# Windows, PowerShell 7. The cache sits next to the existing local platform-tools.
$ErrorActionPreference = "Stop"
$cache = [IO.Path]::GetFullPath("$PSScriptRoot/../.tools/native")
if (!(Test-Path $cache)) { $cache = [IO.Path]::GetFullPath("$PSScriptRoot/.tools/native") }
New-Item -ItemType Directory -Path $cache -Force | Out-Null
function Expand-TimeGardenTool([string]$file,[string]$url,[string]$hash,[string]$marker,[string]$dest='.',[string[]]$entries=@()) {
    $target = Join-Path $cache $file
    if (!(Test-Path -LiteralPath $target)) {
        & curl.exe -fLSs --retry 2 -o "$target.part" $url
        if ($LASTEXITCODE -ne 0) { throw "Download failed for $file" }
        if ((Get-FileHash "$target.part" -Algorithm SHA256).Hash -ne $hash) { throw "SHA-256 failed for $file" }
        Move-Item -LiteralPath "$target.part" -Destination $target
    }
    if ((Get-FileHash $target -Algorithm SHA256).Hash -ne $hash) { throw "SHA-256 failed for $file" }
    if (!(Test-Path "$cache/$marker")) {
        New-Item -ItemType Directory -Path "$cache/$dest" -Force | Out-Null
        & tar.exe -xf $target -C "$cache/$dest" @entries
        if ($LASTEXITCODE -ne 0 -or !(Test-Path "$cache/$marker")) { throw "Extraction failed for $file" }
    }
    Write-Output "Verified $file"
}
$repo='https://dl.google.com/android/repository'
$llvm='android-ndk-r27d/toolchains/llvm/prebuilt/windows-x86_64'
Expand-TimeGardenTool 'ndk.zip' "$repo/android-ndk-r27d-windows.zip" '82094F53E66A76B6A9EC4FC35A5076091A92DE3B91D13C5D4A7CFDB226304C59' "$llvm/bin/clang++.exe" '.' @(
    "$llvm/bin","$llvm/lib/clang","$llvm/sysroot/usr/include","$llvm/sysroot/usr/lib/aarch64-linux-android",
    'android-ndk-r27d/sources/android/native_app_glue','android-ndk-r27d/NOTICE')
Expand-TimeGardenTool 'build.zip' "$repo/build-tools_r35_windows.zip" '5753C679A1B90BCF6FBC9945A2CE39DFB9E74F1DF0831A1E1866AE5B594326F0' 'android-15/aapt2.exe'
Expand-TimeGardenTool 'platform.zip' "$repo/platform-35_r02.zip" '0988CACAD01B38A18A47BAC14A0695F246BC76C1B06C0EEB8EB0DC825AB0C8E0' 'android-35/android.jar' '.' @('android-35/android.jar')
Expand-TimeGardenTool 'xr.aar' 'https://repo.maven.apache.org/maven2/org/khronos/openxr/openxr_loader_for_android/1.1.52/openxr_loader_for_android-1.1.52.aar' '0D6EA1FD6720CFFDE5B1692ED770AD74B856CACB71E3B1C235CBE7688D1CD6F6' 'xr/prefab/modules/headers/include/openxr/openxr.h' 'xr'
Expand-TimeGardenTool 'jdk.zip' 'https://corretto.aws/downloads/resources/17.0.21.1.2/amazon-corretto-17.0.21.1.2-windows-x64-jdk.zip' '2C8F079D861A42574718085186DCCD0A15376DD6922F6ABD395B4BE436D780C2' 'jdk/jdk17.0.21_1/bin/javac.exe' 'jdk'
