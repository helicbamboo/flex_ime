$ErrorActionPreference = "Stop"

$projectRoot = Split-Path -Parent $PSScriptRoot
$qtRoot = "D:\Qt\6.9.0\mingw_64"
$mingwRoot = "C:\Tools\mingw64\bin"
$buildDirectory = Join-Path $projectRoot "build"
$executablePath = Join-Path $buildDirectory "bin\PrivateIme.exe"
$sourcePath = $projectRoot

if (-not (Test-Path $qtRoot)) {
    throw "Qt not found at $qtRoot"
}
$deployTool = Join-Path $qtRoot "bin\windeployqt.exe"
if (-not (Test-Path $deployTool)) {
    throw "windeployqt not found at $deployTool"
}
if (-not (Test-Path (Join-Path $mingwRoot "g++.exe"))) {
    throw "MinGW not found at $mingwRoot"
}

$containsNonAscii = $projectRoot.ToCharArray() | Where-Object { [int]$_ -gt 127 } | Select-Object -First 1
if ($containsNonAscii) {
    $probeName = ".private-ime-subst-$([Guid]::NewGuid().ToString('N'))"
    $probePath = Join-Path $projectRoot $probeName
    $mappedDrive = $null

    New-Item -ItemType File -Path $probePath | Out-Null
    try {
        foreach ($letter in [char[]]"PQRSTUVWXYZ") {
            $candidateDrive = "${letter}:"
            if (Test-Path (Join-Path "$candidateDrive\" $probeName)) {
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

$env:PATH = "$(Join-Path $qtRoot 'bin');$mingwRoot;$env:PATH"
$cmakeCommand = Get-Command cmake -ErrorAction SilentlyContinue
if (-not $cmakeCommand) {
    $cmakeCommand = Get-Command "D:\Qt\Tools\CMake_64\bin\cmake.exe" -ErrorAction Stop
}

$ninjaCommand = Get-Command ninja -ErrorAction SilentlyContinue
if (-not $ninjaCommand) {
    $ninjaCommand = Get-Command "C:\Tools\mingw64\bin\ninja.exe" -ErrorAction Stop
}

Write-Host "Configuring PrivateIme..."
& $cmakeCommand.Source `
    -S $sourcePath `
    -B $buildDirectory `
    -G Ninja `
    -DCMAKE_BUILD_TYPE=Release `
    -DCMAKE_CXX_COMPILER="$(Join-Path $mingwRoot 'g++.exe')" `
    -DCMAKE_PREFIX_PATH=$qtRoot

if ($LASTEXITCODE -ne 0) {
    throw "CMake configuration failed."
}

Write-Host "Building PrivateIme..."
& $cmakeCommand.Source --build $buildDirectory --parallel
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

