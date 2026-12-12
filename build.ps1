param([switch]$Probe)
$ErrorActionPreference = "Stop"
$root = $PSScriptRoot
Set-Location $root
& "$root/fonts.ps1"
$tools = [IO.Path]::GetFullPath("$root/../.tools/native")
if (!(Test-Path $tools)) { $tools = [IO.Path]::GetFullPath("$root/.tools/native") }
$ndk = "$tools/android-ndk-r27d"
$bin = "$ndk/toolchains/llvm/prebuilt/windows-x86_64/bin"
$glue = "$ndk/sources/android/native_app_glue"
$bt = "$tools/android-15"
$android = "$tools/android-35/android.jar"
$env:JAVA_HOME = (Get-ChildItem "$tools/jdk/*" -Directory | Select-Object -First 1).FullName
$java = "$env:JAVA_HOME/bin"
$env:PATH = "$java;$env:PATH"
$xr = "$tools/xr/prefab/modules"
$loader = "$xr/openxr_loader/libs/android.arm64-v8a/libopenxr_loader.so"
$out = "$root/build"
New-Item -ItemType Directory -Force -Path "$out/classes","$out/dex","$root/assets" | Out-Null
function Invoke-Checked([string]$tool) {
    & $tool @args
    if ($LASTEXITCODE -ne 0) {throw "Failed to run $tool (exit $LASTEXITCODE)"}
}
$target = "--target=aarch64-linux-android29"
Invoke-Checked "$bin/clang.exe" $target -c -fPIC -O2 -I $glue "$glue/android_native_app_glue.c" -o "$out/glue.o"
$sources = @(Get-ChildItem src/*.cpp | ForEach-Object FullName)
if ($Probe) { $sources = @("$root/src/main.cpp", "-DPROBE") }
Invoke-Checked "$bin/clang++.exe" $target -std=c++17 -O2 -Wall -Wextra -Wno-missing-field-initializers -fPIC -shared -static-libstdc++ -fvisibility=hidden -I $glue -I $out -I "$xr/headers/include" @sources "$out/glue.o" $loader -landroid -llog -laaudio -lEGL -lGLESv3 -lm "-Wl,-z,max-page-size=16384" "-Wl,--no-undefined" "-Wl,-soname,libtimegarden.so" -o "$out/libtimegarden.so"
Invoke-Checked "$bin/llvm-strip.exe" --strip-unneeded "$out/libtimegarden.so"
Invoke-Checked "$java/javac.exe" --release 8 -classpath $android -encoding UTF-8 -d "$out/classes" src/TimeGardenActivity.java
$classes = @(Get-ChildItem "$out/classes" -Recurse -Filter *.class | ForEach-Object FullName)
Invoke-Checked "$java/java.exe" -cp "$bt/lib/d8.jar" com.android.tools.r8.D8 --min-api 29 --lib $android --output "$out/dex" @classes
Invoke-Checked "$bt/aapt2.exe" compile --dir res -o "$out/resources.zip"
Invoke-Checked "$bt/aapt2.exe" link --manifest AndroidManifest.xml -I $android -A assets -0 bin -o "$out/app.zip" "$out/resources.zip"
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [System.IO.Compression.ZipFile]::Open("$out/app.zip",'Update')
try {
    foreach ($part in @(@("$out/dex/classes.dex","classes.dex"),@($loader,"lib/arm64-v8a/libopenxr_loader.so"),@("$out/libtimegarden.so","lib/arm64-v8a/libtimegarden.so"))) {
        [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,$part[0],$part[1],[System.IO.Compression.CompressionLevel]::Optimal)
    }
} finally { $zip.Dispose() }
Invoke-Checked "$bt/zipalign.exe" -f -P 16 4 "$out/app.zip" "$out/aligned.apk"
$key = "$tools/timegarden-debug.p12"
if (!(Test-Path $key)) {
    Invoke-Checked "$java/keytool.exe" -genkeypair -keystore $key -storetype PKCS12 -storepass android -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Android Debug,O=TimeGarden,C=CN"
}
$apk = if ($Probe) {"$out/probe.apk"} else {"$root/TimeGarden.apk"}
Invoke-Checked "$java/java.exe" -jar "$bt/lib/apksigner.jar" sign --ks $key --ks-pass pass:android --out $apk "$out/aligned.apk"
Invoke-Checked "$java/java.exe" -jar "$bt/lib/apksigner.jar" verify --verbose $apk
Get-Item $apk | Select-Object FullName,Length
