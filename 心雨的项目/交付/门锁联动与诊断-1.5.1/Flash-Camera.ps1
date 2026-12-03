param(
    [Parameter(Mandatory=$true)][ValidatePattern('^COM[1-9][0-9]*$')][string]$Port,
    [switch]$AppOnly,
    [switch]$CheckOnly,
    [string]$Python
)
$ErrorActionPreference = 'Stop'
$delivery = Test-Path -LiteralPath (Join-Path $PSScriptRoot 'flasher_args.json')
$imageRoot = if ($delivery) { $PSScriptRoot } else { Join-Path $PSScriptRoot 'build-camera' }
$manifestPath = Join-Path $imageRoot 'SHA256SUMS.txt'
$manifest = @()
if ($delivery -or (Test-Path -LiteralPath $manifestPath)) {
    $manifest = @(Get-Content -LiteralPath $manifestPath -ErrorAction Stop)
    if (!$manifest.Count) { throw "Empty image manifest: $manifestPath" }
}

function Get-ImageFile([string]$Name) {
    if ([IO.Path]::IsPathRooted($Name)) { throw "Image path must be relative: $Name" }
    $path = [IO.Path]::GetFullPath((Join-Path $imageRoot $Name))
    if (!$path.StartsWith(([IO.Path]::GetFullPath($imageRoot) + '\'), [StringComparison]::OrdinalIgnoreCase)) {
        throw "Image is outside firmware directory: $Name"
    }
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing firmware file: $path" }
    $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($manifest.Count) {
        $matchesForFile = @($manifest | Where-Object { $_ -match ('^[a-f0-9]{64}  ' + [regex]::Escape($Name) + '$') })
        if ($matchesForFile.Count -ne 1 -or $matchesForFile[0].Substring(0,64) -ine $hash) {
            throw "Checksum mismatch or missing entry: $Name"
        }
    }
    Write-Host "$hash  $Name"
    return $path
}

$config = Get-Content -LiteralPath (Get-ImageFile 'flasher_args.json') -Raw | ConvertFrom-Json
if ($config.extra_esptool_args.chip -ne 'esp32s3') { throw 'Expected ESP32-S3 images.' }
$files = @($config.flash_files.PSObject.Properties)
foreach ($part in @('bootloader','partition-table','app','otadata')) {
    $entry = $config.$part
    if (!$entry -or $config.flash_files.($entry.offset) -ne $entry.file) {
        throw "Incomplete flasher_args.json: $part"
    }
}
$parts = @()
$table = [IO.File]::ReadAllBytes((Get-ImageFile $config.'partition-table'.file))
for ($i = 0; $i + 32 -le $table.Length -and [BitConverter]::ToUInt16($table, $i) -eq 0x50AA; $i += 32) {
    $parts += [PSCustomObject]@{
        Name = [Text.Encoding]::ASCII.GetString($table, $i + 12, 16).TrimEnd([char]0)
        Type = $table[$i + 2]
        Subtype = $table[$i + 3]
        Start = [BitConverter]::ToUInt32($table, $i + 4)
        Size = [BitConverter]::ToUInt32($table, $i + 8)
    }
}
if (!$parts.Count) { throw 'Invalid partition table.' }
$flashImages = @()
$otherImages = @()
$appImage = @()
foreach ($file in $files) {
    if ($file.Name -notmatch '^0x[0-9a-f]+$') { throw "Invalid flash address: $($file.Name)" }
    $offset = [Convert]::ToUInt32($file.Name.Substring(2), 16)
    $path = Get-ImageFile $file.Value
    $length = (Get-Item -LiteralPath $path).Length
    if (!$length -or $offset % 4096) { throw "Invalid image size or alignment: $path" }
    if ($file.Name -eq $config.bootloader.offset) {
        $limit = [Convert]::ToUInt32($config.'partition-table'.offset.Substring(2),16)
        if ($offset -ne 0 -or $length -gt $limit) { throw 'Bootloader overlaps partition table.' }
    } elseif ($file.Name -eq $config.'partition-table'.offset) {
        if ($length -gt 4096) { throw 'Partition table exceeds its sector.' }
    } else {
        $target = @($parts | Where-Object { $_.Start -eq $offset })
        if ($target.Count -ne 1 -or $length -gt $target[0].Size) { throw "Image does not fit partition: $path" }
        if ($file.Name -eq $config.app.offset -and ($target[0].Type -ne 0 -or $target[0].Subtype -ne 0)) {
            throw 'Expected a factory app image.'
        }
    }
    # esptool erases entire sectors. Protect app settings, NVS keys and face templates.
    $eraseEnd = $offset + [math]::Ceiling($length / 4096.0) * 4096
    foreach ($partition in $parts) {
        if (($partition.Type -eq 1 -and $partition.Subtype -in @(2,4)) -or $partition.Name -eq 'usb_face_db') {
            if ($offset -lt ($partition.Start + $partition.Size) -and $eraseEnd -gt $partition.Start) {
                throw "Refusing to overwrite $($partition.Name): $path"
            }
        }
    }
    $pair = @($file.Name, $path)
    $flashImages += $pair
    if ($file.Name -eq $config.app.offset) { $appImage = $pair }
    else { $otherImages += $pair }
}
if ($CheckOnly) {
    Write-Output 'Image checks passed. No serial port was opened and no firmware was flashed.'
    return
}
if (!$Python) {
    if ($env:IDF_PYTHON_ENV_PATH) { $Python = Join-Path $env:IDF_PYTHON_ENV_PATH 'Scripts/python.exe' }
    else { $Python = 'C:/Espressif/tools/python/v5.5.5/venv/Scripts/python.exe' }
}
if (!(Test-Path -LiteralPath $Python)) { $Python = (Get-Command python -ErrorAction Stop).Source }
$connection = @('-m','esptool','--chip','esp32s3','--port',$Port,'--baud','460800','--before','default_reset')
$settings = @('--flash_mode',$config.flash_settings.flash_mode,'--flash_freq',$config.flash_settings.flash_freq,
              '--flash_size',$config.flash_settings.flash_size)
Write-Output 'Disconnect camera VBUS and D+/D- before flashing through native USB.'
if ($AppOnly) {
    Write-Output 'Checking installed bootloader, partition table, factory OTA selection and model images first.'
    & $Python @connection --after no_reset verify_flash @settings @otherImages
    if ($LASTEXITCODE -ne 0) { throw 'AppOnly preflight failed. Use full image set for this firmware. No images written.' }
    $flashImages = $appImage
}
& $Python @connection --after hard_reset write_flash @settings @flashImages
if ($LASTEXITCODE -ne 0) { throw 'Firmware flash failed. Check the port, cable and download mode.' }
