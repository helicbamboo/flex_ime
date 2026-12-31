$ErrorActionPreference = "Stop"

$projectRoot = Split-Path -Parent $PSScriptRoot
$executable = Join-Path $projectRoot "build\bin\FlexIme.exe"

if (-not (Test-Path $executable)) {
    throw "FlexIme.exe not found. Run scripts\build.ps1 first."
}

$existingProcess = Get-Process -Name "FlexIme" -ErrorAction SilentlyContinue |
    Select-Object -First 1
if ($null -ne $existingProcess) {
    Write-Host "FlexIme is already running (PID $($existingProcess.Id))."
    exit 0
}

# WMI creates the process from WmiPrvSE instead of the calling PowerShell.
# Launch through the Windows task host so the process is detached from the caller.
$commandLine = '"{0}" --settings --active' -f $executable
$result = Invoke-CimMethod -ClassName Win32_Process -MethodName Create -Arguments @{
    CommandLine = $commandLine
}
if ($result.ReturnValue -ne 0) {
    throw "Unable to start FlexIme.exe (Win32 error $($result.ReturnValue))."
}

