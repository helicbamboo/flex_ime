param(
    [string]$QtRoot
)

$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "dependency-paths.ps1")

$projectRoot = Split-Path -Parent $PSScriptRoot
$qtRoot = Resolve-QtRoot -ExplicitRoot $QtRoot
$source = Join-Path $projectRoot "build\bin"
$sourceData = Join-Path $projectRoot "data"
$dist = Join-Path $projectRoot "dist"

if (-not (Test-Path (Join-Path $source "FlexIme.exe"))) {
    throw "Build output not found. Run scripts\build.ps1 first."
}

$resolvedProject = [System.IO.Path]::GetFullPath($projectRoot)
$resolvedDist = [System.IO.Path]::GetFullPath($dist)
if (-not $resolvedDist.StartsWith($resolvedProject, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "Refusing to remove a directory outside the project."
}

if (Test-Path $dist) {
    Remove-Item -LiteralPath $dist -Recurse -Force
}
New-Item -ItemType Directory -Path $dist | Out-Null

Copy-Item -LiteralPath (Join-Path $source "FlexIme.exe") -Destination $dist

# Package the repository's default dictionary and rules, never local user state.
$distData = Join-Path $dist "data"
New-Item -ItemType Directory -Path $distData | Out-Null
foreach ($fileName in @("candidates.json", "input-rules.json")) {
    $sourceFile = Join-Path $sourceData $fileName
    if (-not (Test-Path -LiteralPath $sourceFile -PathType Leaf)) {
        throw "Repository data file not found: $sourceFile"
    }
    Copy-Item -LiteralPath $sourceFile -Destination $distData
}

foreach ($fileName in @("LICENSE", "README.md", "THIRD_PARTY_NOTICES.md")) {
    $sourceFile = Join-Path $projectRoot $fileName
    if (Test-Path -LiteralPath $sourceFile -PathType Leaf) {
        Copy-Item -LiteralPath $sourceFile -Destination $dist
    }
}

$windeployqt = Join-Path $qtRoot "bin\windeployqt.exe"
& $windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw `
    (Join-Path $dist "FlexIme.exe")
if ($LASTEXITCODE -ne 0) {
    throw "windeployqt failed."
}

Write-Host "Package ready: $dist"

