$ErrorActionPreference = "Stop"

$projectRoot = Split-Path -Parent $PSScriptRoot
$qtRoot = "D:\Qt\6.9.0\mingw_64"
$source = Join-Path $projectRoot "build\bin"
$dist = Join-Path $projectRoot "dist"

if (-not (Test-Path (Join-Path $source "PrivateIme.exe"))) {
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

Copy-Item -LiteralPath (Join-Path $source "PrivateIme.exe") -Destination $dist
Copy-Item -LiteralPath (Join-Path $source "data") -Destination $dist -Recurse

$windeployqt = Join-Path $qtRoot "bin\windeployqt.exe"
& $windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw `
    (Join-Path $dist "PrivateIme.exe")
if ($LASTEXITCODE -ne 0) {
    throw "windeployqt failed."
}

Write-Host "Package ready: $dist"

