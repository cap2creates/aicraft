param(
    [string]$Configuration = "Release",
    [switch]$SkipAssets
)

$ErrorActionPreference = "Stop"

$projectRoot = [System.IO.Path]::GetFullPath($PSScriptRoot)
$buildDir = Join-Path $projectRoot "build"
$outputPath = Join-Path $buildDir "aicraft.exe"

if (-not $SkipAssets) {
    & (Join-Path $projectRoot "prepare_assets.ps1")
    if ($LASTEXITCODE -ne 0) {
        throw "Asset preparation failed."
    }
}

New-Item -ItemType Directory -Force -Path $buildDir | Out-Null

$commonFlags = @(
    "-std=gnu++20",
    "-Wall",
    "-Wextra",
    "-Wpedantic",
    "-I$projectRoot\src"
)

if ($Configuration -eq "Debug") {
    $commonFlags += @("-O0", "-g")
} else {
    $commonFlags += @("-O2")
}

$sourceFiles = @(
    (Join-Path $projectRoot "src\main.cpp"),
    (Join-Path $projectRoot "src\app.cpp"),
    (Join-Path $projectRoot "src\beta_blocks.cpp"),
    (Join-Path $projectRoot "src\beta_timer.cpp"),
    (Join-Path $projectRoot "src\beta_world.cpp"),
    (Join-Path $projectRoot "src\bitmap_font.cpp"),
    (Join-Path $projectRoot "src\config.cpp"),
    (Join-Path $projectRoot "src\image_loader.cpp"),
    (Join-Path $projectRoot "src\world_store.cpp")
)

$linkFlags = @(
    "-o", $outputPath,
    "-lopengl32",
    "-lglu32",
    "-lgdi32",
    "-luser32",
    "-lshell32",
    "-lwinmm",
    "-lgdiplus"
)

$compilerArgs = $commonFlags + $sourceFiles + $linkFlags

Write-Host "Building $outputPath"
& g++ $compilerArgs
if ($LASTEXITCODE -ne 0) {
    throw "Build failed."
}

Write-Host "Build complete: $outputPath"
