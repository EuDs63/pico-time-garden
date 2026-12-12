$ErrorActionPreference='Stop'
$root = Split-Path $PSScriptRoot -Parent
Push-Location $root
try {
    New-Item -ItemType Directory -Force build | Out-Null
    foreach ($name in 'gesture','world','audio','flower') {
        $files = @("tests/${name}_test.cpp")
        if ($name -ne 'audio') { $files += 'src/world.cpp' }
        if ($name -eq 'gesture') { $files += 'src/interactions.cpp' }
        if ($name -eq 'flower') { $files += 'src/flora.cpp','src/mesh.cpp' }
        $program = "$root/build/${name}_test.exe"
        & g++.exe -std=c++17 -O2 -Wall -Wextra -Itests -Isrc @files -o $program
        if ($LASTEXITCODE) {throw "Build failed for $name"}
        & $program
        if ($LASTEXITCODE) {throw "Test failed for $name"}
    }
} finally {Pop-Location}
