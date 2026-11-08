$ErrorActionPreference = "Stop"

$projectRoot = Split-Path -Parent $PSScriptRoot
$executable = Join-Path $projectRoot "build\bin\PrivateIme.exe"

if (-not (Test-Path $executable)) {
    throw "PrivateIme.exe not found. Run scripts\build.ps1 first."
}

$existingProcess = Get-Process -Name "PrivateIme" -ErrorAction SilentlyContinue |
    Select-Object -First 1
if ($null -ne $existingProcess) {
    Write-Host "PrivateIme is already running (PID $($existingProcess.Id))."
    exit 0
}

# WMI creates the process from WmiPrvSE instead of the calling PowerShell.
# That keeps it outside Codex's job object when Codex closes.
$commandLine = '"{0}" --settings --active' -f $executable
$result = Invoke-CimMethod -ClassName Win32_Process -MethodName Create -Arguments @{
    CommandLine = $commandLine
}
if ($result.ReturnValue -ne 0) {
    throw "Unable to start PrivateIme.exe (Win32 error $($result.ReturnValue))."
}

