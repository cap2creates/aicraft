param(
    [string]$ReferenceDir = (Join-Path $PSScriptRoot "..\Beta 1.7.3 (1)\Beta 1.7.3"),
    [string]$OutputDir = (Join-Path $PSScriptRoot "runtime\assets")
)

$ErrorActionPreference = "Stop"

$referenceDir = [System.IO.Path]::GetFullPath($ReferenceDir)
$outputDir = [System.IO.Path]::GetFullPath($OutputDir)
$toolPath = Join-Path $PSScriptRoot "tools\extract_beta_assets.py"
$jarPath = Join-Path $referenceDir "jars\minecraft.jar"
$indexPath = Join-Path $referenceDir "minecraft\game\assets\indexes\b1.7.json"

function Get-LatestWriteTimeUtc([string[]]$Paths) {
    $latest = [datetime]::MinValue
    foreach ($path in $Paths) {
        if (-not (Test-Path $path)) {
            continue
        }

        $timestamp = (Get-Item $path).LastWriteTimeUtc
        if ($timestamp -gt $latest) {
            $latest = $timestamp
        }
    }

    return $latest
}

$requiredOutputs = @(
    (Join-Path $outputDir "terrain.png"),
    (Join-Path $outputDir "gui\gui.png"),
    (Join-Path $outputDir "gui\icons.png"),
    (Join-Path $outputDir "font\default.png"),
    (Join-Path $outputDir "font.txt"),
    (Join-Path $outputDir "sound_manifest.json")
)

$allOutputsExist = $true
foreach ($outputPath in $requiredOutputs) {
    if (-not (Test-Path $outputPath)) {
        $allOutputsExist = $false
        break
    }
}

if ($allOutputsExist) {
    $latestInput = Get-LatestWriteTimeUtc @($jarPath, $indexPath, $toolPath, $PSCommandPath)
    $earliestOutput = ($requiredOutputs | ForEach-Object { (Get-Item $_).LastWriteTimeUtc } | Measure-Object -Minimum).Minimum
    if ($earliestOutput -ge $latestInput) {
        Write-Host "Beta 1.7.3 assets are up to date under $outputDir"
        exit 0
    }
}

Write-Host "Preparing Beta 1.7.3 assets from $referenceDir"
& python $toolPath --reference-dir $referenceDir --output-dir $outputDir
if ($LASTEXITCODE -ne 0) {
    throw "Asset extraction failed."
}

Write-Host "Assets ready under $outputDir"
