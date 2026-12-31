function Test-QtRoot {
    param([string]$Root)

    if ([string]::IsNullOrWhiteSpace($Root)) {
        return $false
    }

    $deployTool = Join-Path $Root "bin\windeployqt.exe"
    $configFile = Join-Path $Root "lib\cmake\Qt6\Qt6Config.cmake"
    return (Test-Path -LiteralPath $deployTool -PathType Leaf) -and
        (Test-Path -LiteralPath $configFile -PathType Leaf)
}

function Get-ConfiguredPath {
    param(
        [string]$Explicit,
        [string[]]$EnvironmentVariables
    )

    if (-not [string]::IsNullOrWhiteSpace($Explicit)) {
        return $Explicit
    }

    foreach ($variableName in $EnvironmentVariables) {
        $value = [Environment]::GetEnvironmentVariable($variableName)
        if (-not [string]::IsNullOrWhiteSpace($value)) {
            return $value
        }
    }

    return $null
}

function Resolve-FullPath {
    param([string]$Path)

    return (Resolve-Path -LiteralPath $Path -ErrorAction Stop).Path
}

function Resolve-QtRoot {
    param([string]$ExplicitRoot)

    $configured = Get-ConfiguredPath $ExplicitRoot @("QT_ROOT", "QTDIR")
    if (-not [string]::IsNullOrWhiteSpace($configured)) {
        if (-not (Test-QtRoot $configured)) {
            throw "Qt root is invalid: $configured. Pass -QtRoot or set QT_ROOT to a Qt 6.8+ MinGW 64-bit directory."
        }
        return Resolve-FullPath $configured
    }

    $deployCommand = Get-Command "windeployqt.exe" -CommandType Application -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($null -ne $deployCommand) {
        $deployPath = if ($deployCommand.Path) { $deployCommand.Path } else { $deployCommand.Source }
        $binDirectory = Split-Path -Parent $deployPath
        $candidate = Split-Path -Parent $binDirectory
        if (Test-QtRoot $candidate) {
            return Resolve-FullPath $candidate
        }
    }

    $searchRoots = @()
    if (-not [string]::IsNullOrWhiteSpace($env:USERPROFILE)) {
        $searchRoots += (Join-Path $env:USERPROFILE "Qt")
    }
    $searchRoots += @("C:\Qt", "D:\Qt")

    $seen = @{}
    foreach ($searchRoot in $searchRoots) {
        if ([string]::IsNullOrWhiteSpace($searchRoot) -or
            -not (Test-Path -LiteralPath $searchRoot -PathType Container) -or
            $seen.ContainsKey($searchRoot)) {
            continue
        }
        $seen[$searchRoot] = $true

        $versionDirectories = Get-ChildItem -LiteralPath $searchRoot -Directory -ErrorAction SilentlyContinue |
            Where-Object {
                $_.Name -match '^6\.(\d+)(?:\.|$)' -and [int]$Matches[1] -ge 8
            } |
            Sort-Object {
                try {
                    [version]$_.Name
                } catch {
                    [version]"0.0"
                }
            } -Descending

        foreach ($versionDirectory in $versionDirectories) {
            $candidate = Join-Path $versionDirectory.FullName "mingw_64"
            if (Test-QtRoot $candidate) {
                return Resolve-FullPath $candidate
            }
        }
    }

    throw "Qt 6.8+ MinGW 64-bit not found. Pass -QtRoot or set QT_ROOT (for example C:\Qt\6.8.1\mingw_64)."
}

function Resolve-MingwRoot {
    param(
        [string]$ExplicitRoot,
        [string]$QtRoot
    )

    $configured = Get-ConfiguredPath $ExplicitRoot @("MINGW_ROOT")
    if (-not [string]::IsNullOrWhiteSpace($configured)) {
        if (-not (Test-Path -LiteralPath (Join-Path $configured "g++.exe") -PathType Leaf)) {
            throw "MinGW root is invalid: $configured. Pass -MingwRoot or set MINGW_ROOT to the directory containing g++.exe."
        }
        return Resolve-FullPath $configured
    }

    $candidates = New-Object System.Collections.Generic.List[string]

    $gppCommand = Get-Command "g++.exe" -CommandType Application -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($null -ne $gppCommand) {
        $gppPath = if ($gppCommand.Path) { $gppCommand.Path } else { $gppCommand.Source }
        if (-not [string]::IsNullOrWhiteSpace($gppPath)) {
            $candidates.Add((Split-Path -Parent $gppPath))
        }
    }

    $qtInstallRoot = Split-Path -Parent (Split-Path -Parent $QtRoot)
    $qtToolsRoot = Join-Path $qtInstallRoot "Tools"
    if (Test-Path -LiteralPath $qtToolsRoot -PathType Container) {
        $mingwDirectories = Get-ChildItem -LiteralPath $qtToolsRoot -Directory -Filter "mingw*_64" -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending
        foreach ($directory in $mingwDirectories) {
            $candidates.Add((Join-Path $directory.FullName "bin"))
        }
    }

    $candidates.Add("C:\Tools\mingw64\bin")
    $candidates.Add("C:\msys64\mingw64\bin")

    foreach ($candidate in $candidates) {
        if (Test-Path -LiteralPath (Join-Path $candidate "g++.exe") -PathType Leaf) {
            return Resolve-FullPath $candidate
        }
    }

    throw "MinGW-w64 not found. Pass -MingwRoot or set MINGW_ROOT to the directory containing g++.exe."
}

function Resolve-ToolPath {
    param(
        [string]$ExplicitPath,
        [string]$EnvironmentVariable,
        [string]$CommandName,
        [string[]]$CandidatePaths,
        [string]$DisplayName,
        [string]$Hint
    )

    $configured = Get-ConfiguredPath $ExplicitPath @($EnvironmentVariable)
    if (-not [string]::IsNullOrWhiteSpace($configured)) {
        if (-not (Test-Path -LiteralPath $configured -PathType Leaf)) {
            throw "$DisplayName not found at $configured. $Hint"
        }
        return Resolve-FullPath $configured
    }

    $command = Get-Command $CommandName -CommandType Application -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($null -ne $command) {
        $commandPath = if ($command.Path) { $command.Path } else { $command.Source }
        if (-not [string]::IsNullOrWhiteSpace($commandPath) -and
            (Test-Path -LiteralPath $commandPath -PathType Leaf)) {
            return Resolve-FullPath $commandPath
        }
    }

    foreach ($candidate in $CandidatePaths) {
        if (-not [string]::IsNullOrWhiteSpace($candidate) -and
            (Test-Path -LiteralPath $candidate -PathType Leaf)) {
            return Resolve-FullPath $candidate
        }
    }

    throw "$DisplayName not found. $Hint"
}

function Resolve-CMakePath {
    param(
        [string]$ExplicitPath,
        [string]$QtRoot,
        [string]$MingwRoot
    )

    $configured = Get-ConfiguredPath $ExplicitPath @("CMAKE_EXE")
    if ([string]::IsNullOrWhiteSpace($configured) -and
        -not [string]::IsNullOrWhiteSpace($MingwRoot)) {
        $mingwCMake = Join-Path $MingwRoot "cmake.exe"
        if (Test-Path -LiteralPath $mingwCMake -PathType Leaf) {
            return Resolve-FullPath $mingwCMake
        }
    }

    $qtInstallRoot = Split-Path -Parent (Split-Path -Parent $QtRoot)
    $candidates = @(
        (Join-Path $qtInstallRoot "Tools\CMake_64\bin\cmake.exe")
    )
    if (-not [string]::IsNullOrWhiteSpace($env:ProgramFiles)) {
        $candidates += (Join-Path $env:ProgramFiles "CMake\bin\cmake.exe")
    }

    return Resolve-ToolPath `
        -ExplicitPath $ExplicitPath `
        -EnvironmentVariable "CMAKE_EXE" `
        -CommandName "cmake.exe" `
        -CandidatePaths $candidates `
        -DisplayName "CMake" `
        -Hint "Pass -CmakePath, set CMAKE_EXE, or add cmake to PATH."
}

function Resolve-NinjaPath {
    param(
        [string]$ExplicitPath,
        [string]$QtRoot,
        [string]$MingwRoot
    )

    $qtInstallRoot = Split-Path -Parent (Split-Path -Parent $QtRoot)
    $candidates = @(
        (Join-Path $MingwRoot "ninja.exe"),
        (Join-Path $qtInstallRoot "Tools\Ninja\ninja.exe")
    )

    return Resolve-ToolPath `
        -ExplicitPath $ExplicitPath `
        -EnvironmentVariable "NINJA_EXE" `
        -CommandName "ninja.exe" `
        -CandidatePaths $candidates `
        -DisplayName "Ninja" `
        -Hint "Pass -NinjaPath, set NINJA_EXE, or add ninja to PATH."
}
