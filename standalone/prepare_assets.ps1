param(
    [string]$ReferenceDir = (Join-Path $PSScriptRoot "..\Beta 1.7.3 (1)\Beta 1.7.3"),
    [string]$OutputDir = (Join-Path $PSScriptRoot "runtime\assets")
)

$ErrorActionPreference = "Stop"

$referenceDir = [System.IO.Path]::GetFullPath($ReferenceDir)
$outputDir = [System.IO.Path]::GetFullPath($OutputDir)
$toolPath = Join-Path $PSScriptRoot "tools\extract_beta_assets.py"

Write-Host "Preparing Beta 1.7.3 assets from $referenceDir"
& python $toolPath --reference-dir $referenceDir --output-dir $outputDir
if ($LASTEXITCODE -ne 0) {
    throw "Asset extraction failed."
}

Write-Host "Assets ready under $outputDir"
