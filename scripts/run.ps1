$ErrorActionPreference = "Stop"

$projectRoot = Split-Path -Parent $PSScriptRoot
$executable = Join-Path $projectRoot "build\bin\PrivateIme.exe"
$qtBin = "D:\Qt\6.9.0\mingw_64\bin"
$mingwBin = "C:\Tools\mingw64\bin"

if (-not (Test-Path $executable)) {
    throw "PrivateIme.exe not found. Run scripts\build.ps1 first."
}

$env:PATH = "$qtBin;$mingwBin;$env:PATH"
Start-Process -FilePath $executable -ArgumentList "--settings", "--active"

