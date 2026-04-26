param(
    [string]$Configuration = "Release",
    [switch]$SkipAssets
)

$ErrorActionPreference = "Stop"

$projectRoot = [System.IO.Path]::GetFullPath($PSScriptRoot)
$buildDir = Join-Path $projectRoot "build"
$objectDir = Join-Path $buildDir "obj"
$outputPath = Join-Path $buildDir "aicraft.exe"

if (-not $SkipAssets) {
    & (Join-Path $projectRoot "prepare_assets.ps1")
    if ($LASTEXITCODE -ne 0) {
        throw "Asset preparation failed."
    }
}

New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
New-Item -ItemType Directory -Force -Path $objectDir | Out-Null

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

$headerFiles = Get-ChildItem -Path (Join-Path $projectRoot "src") -Filter "*.h" -File
$latestHeaderWriteTimeUtc = [datetime]::MinValue
foreach ($headerFile in $headerFiles) {
    if ($headerFile.LastWriteTimeUtc -gt $latestHeaderWriteTimeUtc) {
        $latestHeaderWriteTimeUtc = $headerFile.LastWriteTimeUtc
    }
}

$flagStampPath = Join-Path $buildDir "build_flags.txt"
$flagStamp = ($commonFlags + $linkFlags) -join "`n"
$forceRecompile = $true
if (Test-Path $flagStampPath) {
    $existingStamp = Get-Content -Raw -Path $flagStampPath
    $forceRecompile = $existingStamp.TrimEnd("`r", "`n") -ne $flagStamp
}

$objectFiles = @()
$compiledSources = 0

foreach ($sourceFile in $sourceFiles) {
    $objectFile = Join-Path $objectDir (([System.IO.Path]::GetFileNameWithoutExtension($sourceFile)) + ".o")
    $objectFiles += $objectFile

    $needsCompile = $forceRecompile -or -not (Test-Path $objectFile)
    if (-not $needsCompile) {
        $objectTimestamp = (Get-Item $objectFile).LastWriteTimeUtc
        $sourceTimestamp = (Get-Item $sourceFile).LastWriteTimeUtc
        $needsCompile = $sourceTimestamp -gt $objectTimestamp -or $latestHeaderWriteTimeUtc -gt $objectTimestamp
    }

    if (-not $needsCompile) {
        continue
    }

    Write-Host "Compiling $([System.IO.Path]::GetFileName($sourceFile))"
    & g++ $commonFlags "-c" $sourceFile "-o" $objectFile
    if ($LASTEXITCODE -ne 0) {
        throw "Build failed."
    }

    ++$compiledSources
}

$needsLink = $forceRecompile -or -not (Test-Path $outputPath)
if (-not $needsLink) {
    $outputTimestamp = (Get-Item $outputPath).LastWriteTimeUtc
    foreach ($objectFile in $objectFiles) {
        if ((Get-Item $objectFile).LastWriteTimeUtc -gt $outputTimestamp) {
            $needsLink = $true
            break
        }
    }
}

if ($needsLink) {
    Write-Host "Linking $outputPath"
    & g++ $commonFlags $objectFiles $linkFlags
    if ($LASTEXITCODE -ne 0) {
        throw "Build failed."
    }
} else {
    Write-Host "Executable is up to date: $outputPath"
}

$flagStamp | Set-Content -Path $flagStampPath -Encoding ascii -NoNewline
Write-Host "Build complete: $outputPath ($compiledSources source file(s) compiled)"
