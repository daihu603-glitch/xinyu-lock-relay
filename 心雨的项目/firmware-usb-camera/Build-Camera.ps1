param([string]$Drive = 'Q', [ValidateRange(1, 32)][int]$Jobs = 6)
$ErrorActionPreference = 'Stop'
if ($Drive -notmatch '^[D-Zd-z]$') { throw 'Use one drive letter from D through Z.' }
$rootPath = [IO.Path]::GetFullPath($PSScriptRoot).TrimEnd('\')
$driveRoot = $Drive.ToUpper() + ':/'
$mapping = & "$env:SystemRoot/System32/subst.exe"
if (Test-Path -LiteralPath $driveRoot) {
    $expected = $Drive.ToUpper() + ':\: => ' + $rootPath
    if (!($mapping | Where-Object { $_.Trim() -ieq $expected })) {
        # A sandbox can inherit Q: while subst cannot enumerate the parent mapping.
        # Compare the final kernel paths of the actual project files before reusing it.
        if (!('LockCameraBuildPath' -as [type])) {
            Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32.SafeHandles;
public static class LockCameraBuildPath {
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern uint GetFinalPathNameByHandle(SafeFileHandle file, StringBuilder path, uint size, uint flags);
}
'@
        }
        function Get-PhysicalProjectPath([string]$Path) {
            $stream = [IO.File]::OpenRead($Path)
            try {
                $buffer = [Text.StringBuilder]::new(4096)
                $length = [LockCameraBuildPath]::GetFinalPathNameByHandle($stream.SafeFileHandle, $buffer, 4096, 0)
                if (!$length -or $length -ge 4096) { throw 'Could not verify build drive mapping.' }
                return $buffer.ToString()
            } finally { $stream.Dispose() }
        }
        $mappedFile = Get-PhysicalProjectPath (Join-Path $driveRoot 'CMakeLists.txt')
        $projectFile = Get-PhysicalProjectPath (Join-Path $rootPath 'CMakeLists.txt')
        if ($mappedFile -ine $projectFile) {
            throw "$Drive`: is already used by another drive. Choose -Drive with an unused letter."
        }
    }
} else {
    & "$env:SystemRoot/System32/subst.exe" ($Drive.ToUpper() + ':') $rootPath
    if ($LASTEXITCODE -ne 0) { throw 'Could not create an ASCII build path.' }
}
$env:PYTHONUTF8 = '1'
$env:PYTHONIOENCODING = 'utf-8'
if (!$env:IDF_PATH) { $env:IDF_PATH = 'D:\esp\.espressif\v5.5.5\esp-idf' }
if (!(Test-Path -LiteralPath "$env:IDF_PATH/tools/idf.py")) { throw 'Activate ESP-IDF 5.5.5 PowerShell first.' }
# Defaults for the current developer PC; an activated ESP-IDF shell takes precedence.
if (!$env:IDF_PYTHON_ENV_PATH) { $env:IDF_PYTHON_ENV_PATH = 'C:\Espressif\tools\python\v5.5.5\venv' }
if (!$env:IDF_TOOLS_PATH) { $env:IDF_TOOLS_PATH = 'C:\Espressif\tools' }
if (!$env:ESP_ROM_ELF_DIR) {
    $rom = Join-Path $env:IDF_TOOLS_PATH 'esp-rom-elfs/20241011'
    if (Test-Path -LiteralPath $rom) { $env:ESP_ROM_ELF_DIR = $rom }
}
$tools = @(
    "$env:IDF_PYTHON_ENV_PATH/Scripts",
    'C:\Espressif\tools\cmake\3.30.2\bin',
    'C:\Espressif\tools\ninja\1.12.1',
    'C:\Espressif\tools\ccache\4.12.1\ccache-4.12.1-windows-x86_64',
    'C:\Espressif\tools\xtensa-esp-elf\esp-14.2.0_20260121\xtensa-esp-elf\bin'
)
$env:PATH = (($tools | Where-Object { Test-Path -LiteralPath $_ }) -join ';') + ';' + $env:PATH
$cmake = (Get-Command cmake.exe -ErrorAction Stop).Source
& $cmake -S $driveRoot -B "$driveRoot/build-camera" -G Ninja `
    "-DCMAKE_TOOLCHAIN_FILE=$env:IDF_PATH/tools/cmake/toolchain-esp32s3.cmake" `
    -DIDF_TARGET=esp32s3 "-DSDKCONFIG=$driveRoot/sdkconfig"
if ($LASTEXITCODE -ne 0) { throw 'Camera firmware configuration failed.' }
& $cmake --build "$driveRoot/build-camera" --parallel $Jobs
if ($LASTEXITCODE -ne 0) { throw 'Camera firmware build failed.' }
Write-Output "Built $rootPath\build-camera\LOCK.bin"
Write-Output 'Disconnect the camera and its VBUS supply before using the native USB port to flash.'
