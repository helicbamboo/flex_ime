param(
    [string]$QtRoot,
    [string]$MingwRoot,
    [string]$CmakePath,
    [string]$NinjaPath
)

$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "dependency-paths.ps1")

$projectRoot = Split-Path -Parent $PSScriptRoot
$qtRoot = Resolve-QtRoot -ExplicitRoot $QtRoot
$mingwRoot = Resolve-MingwRoot -ExplicitRoot $MingwRoot -QtRoot $qtRoot
$cmakeExe = Resolve-CMakePath -ExplicitPath $CmakePath -QtRoot $qtRoot -MingwRoot $mingwRoot
$ninjaExe = Resolve-NinjaPath -ExplicitPath $NinjaPath -QtRoot $qtRoot -MingwRoot $mingwRoot
$buildDirectory = Join-Path $projectRoot "build"
$executablePath = Join-Path $buildDirectory "bin\FlexIme.exe"
$sourcePath = $projectRoot

$deployTool = Join-Path $qtRoot "bin\windeployqt.exe"

$containsNonAscii = $projectRoot.ToCharArray() | Where-Object { [int]$_ -gt 127 } | Select-Object -First 1
if ($containsNonAscii) {
    $probeName = ".flex-ime-subst-$([Guid]::NewGuid().ToString('N'))"
    $probePath = Join-Path $projectRoot $probeName
    $mappedDrive = $null

    New-Item -ItemType File -Path $probePath | Out-Null
    try {
        foreach ($letter in [char[]]"PQRSTUVWXYZ") {
            $candidateDrive = "${letter}:"
            if (Test-Path "${candidateDrive}\$probeName") {
                $mappedDrive = $candidateDrive
                break
            }
        }

        if ($null -eq $mappedDrive) {
            foreach ($letter in [char[]]"PQRSTUVWXYZ") {
                $candidateDrive = "${letter}:"
                if (Test-Path "$candidateDrive\") {
                    continue
                }

                & subst.exe $candidateDrive $projectRoot
                if ($LASTEXITCODE -eq 0) {
                    $mappedDrive = $candidateDrive
                    break
                }
            }
        }

        if ($null -eq $mappedDrive) {
            throw "Unable to find a free drive letter for the ASCII build path."
        }
    } finally {
        Remove-Item -LiteralPath $probePath -Force -ErrorAction SilentlyContinue
    }

    $sourcePath = "$mappedDrive\"
    $buildDirectory = "$mappedDrive\build"
    Write-Host "Qt moc requires an ASCII build path; using $mappedDrive -> $projectRoot"
}

$env:PATH = "$(Join-Path $qtRoot 'bin');$mingwRoot;$(Split-Path -Parent $ninjaExe);$env:PATH"

Write-Host "Configuring FlexIme..."
& $cmakeExe `
    -S $sourcePath `
    -B $buildDirectory `
    -G Ninja `
    -DCMAKE_BUILD_TYPE=Release `
    "-DCMAKE_MAKE_PROGRAM=$ninjaExe" `
    -DCMAKE_CXX_COMPILER="$(Join-Path $mingwRoot 'g++.exe')" `
    "-DCMAKE_PREFIX_PATH=$qtRoot"

if ($LASTEXITCODE -ne 0) {
    throw "CMake configuration failed."
}

Write-Host "Building FlexIme..."
& $cmakeExe --build $buildDirectory --parallel
if ($LASTEXITCODE -ne 0) {
    throw "Build failed."
}

Write-Host "Deploying Qt runtime..."
& $deployTool `
    --release `
    --no-translations `
    --dir (Split-Path -Parent $executablePath) `
    $executablePath
if ($LASTEXITCODE -ne 0) {
    throw "Qt runtime deployment failed."
}

Write-Host ""
Write-Host "Build complete:"
Write-Host "  $executablePath"

