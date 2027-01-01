<#
.SYNOPSIS
  Physical-device commands for the Xteink X3: backup, flash, restore and
  serial log. Every write asks you to type a confirmation word.

.DESCRIPTION
  tools\x3-device.ps1 ports              List serial ports and mark the X3.
  tools\x3-device.ps1 info               Chip, MAC, flash size, partition table,
                                         active app slot, backups, last deploy.
  tools\x3-device.ps1 backup -Full       Full 16 MB backup, verified against the
                                         device (the golden backup; needed once).
  tools\x3-device.ps1 backup             Backup of the app slot (2 MB at 0x10000).
  tools\x3-device.ps1 backups            List this device's backups and re-check
                                         their SHA-256 (no device needed).
  tools\x3-device.ps1 verify <file>      Compare a backup or image with the flash.
  tools\x3-device.ps1 flash [-Image f]   Checks, app-slot backup, then writes the
                                         app at 0x10000 (type FLASH) and logs boot.
  tools\x3-device.ps1 deploy [-Source main|current]
                                         Build and test origin/main (in
                                         .cache\deploy\main) or this checkout,
                                         then flash as above.
  tools\x3-device.ps1 build [-Source main|current]
                                         Build and test without device access.
  tools\x3-device.ps1 restore <file>     Write a backup back (type RESTORE).
  tools\x3-device.ps1 log [-Seconds N]   Save the serial output to .cache\device.
  tools\x3-device.ps1 monitor            Interactive serial monitor.

  Options: -Port COMx (default: the single Espressif USB port), -BackupDir
  (default %USERPROFILE%\x3-backups), -WaitSeconds (how long to wait for the
  port; a sleeping X3 has no USB port: press Power while it waits, or wait
  for a timed wake; deploy connects before it builds), -Seconds (log length,
  0 skips the boot log after flash), -SkipTests, -WifiConfig <file>, -Profile <file>,
  -AllowOpenWifi, -Address (verify/restore without metadata), -ConfirmWord
  (the word you typed, for non-interactive use).

  Only app-only writes at 0x10000 are offered: the tested update path. The
  bootloader, partition table, otadata and eFuses are never written.
#>
[CmdletBinding()]
param(
  [Parameter(Position = 0)]
  [ValidateSet('ports', 'info', 'backup', 'backups', 'verify', 'flash', 'deploy', 'build', 'restore', 'log', 'monitor')]
  [string]$Command = 'info',
  [Parameter(Position = 1)]
  [string]$Path,
  [string]$Port,
  [string]$Image,
  [ValidateSet('main', 'current')]
  [string]$Source = 'main',
  [string]$BackupDir = (Join-Path $HOME 'x3-backups'),
  [switch]$Full,
  [int]$Seconds = 120,
  [int]$WaitSeconds = 90,
  [string]$ConfirmWord,
  [switch]$SkipTests,
  [string]$WifiConfig,
  [string]$Profile,
  [switch]$AllowOpenWifi,
  [string]$Address
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

$FlashSize = 0x1000000
$AppAddress = 0x10000
$AppSize = 0x200000
$EspressifVid = 'VID_303A'
$Esp32C3ChipId = 5
$Script:DevicePort = $null

function Write-Step([string]$Text) { Write-Host "`n== $Text" -ForegroundColor Cyan }
function Format-Address([int64]$Value) { '0x{0:X}' -f $Value }

function Find-PioTool([string]$Name) {
  $penv = Join-Path $HOME ".platformio\penv\Scripts\$Name.exe"
  if (Test-Path $penv) { return $penv }
  $found = Get-Command $Name -ErrorAction SilentlyContinue
  if ($found) { return $found.Source }
  throw "$Name not found: install PlatformIO Core (it provides esptool and pyserial)."
}

function Get-X3Ports {
  Get-CimInstance Win32_PnPEntity | Where-Object { $_.Name -match '\((COM\d+)\)' } | ForEach-Object {
    $null = $_.Name -match '\((COM\d+)\)'
    [pscustomobject]@{ Port = $Matches[1]; X3 = $_.DeviceID -match $EspressifVid; Name = $_.Name }
  }
}

function Get-DevicePort {
  if ($Script:DevicePort) { return $Script:DevicePort }
  if ($Port) { $Script:DevicePort = $Port; return $Port }
  $deadline = (Get-Date).AddSeconds($WaitSeconds)
  $prompted = $false
  while ($true) {
    $candidates = @(Get-X3Ports | Where-Object X3)
    if ($candidates.Count -gt 1) {
      throw "Several Espressif ports ($($candidates.Port -join ', ')): pass -Port COMx."
    }
    if ($candidates.Count -eq 1) {
      $Script:DevicePort = $candidates[0].Port
      Write-Host "X3 port: $($Script:DevicePort) ($($candidates[0].Name))"
      return $Script:DevicePort
    }
    if ((Get-Date) -gt $deadline) {
      throw 'No X3 USB port found. Connect the data cable, press Power to wake the X3 and try again (or pass -Port).'
    }
    if (-not $prompted) {
      Write-Host "Waiting up to $WaitSeconds s for the X3: connect the USB cable and press Power (a sleeping X3 has no USB port)..." -ForegroundColor Yellow
      $prompted = $true
    }
    Start-Sleep -Milliseconds 250
  }
}

# Every call resets into the ROM bootloader and, unless -Reset, stays there:
# the app would otherwise deep-sleep and drop the USB port between calls.
function Invoke-Esptool([string[]]$Arguments, [switch]$Reset) {
  $ErrorActionPreference = 'Continue'  # esptool notes on stderr are not failures
  $after = if ($Reset) { 'hard-reset' } else { 'no-reset' }
  $all = @('--chip', 'esp32c3', '--port', (Get-DevicePort), '--baud', '921600',
    '--before', 'default-reset', '--after', $after) + $Arguments
  $output = & (Find-PioTool 'esptool') @all 2>&1 | ForEach-Object { "$_" }
  $code = $LASTEXITCODE
  $output | Where-Object { $_ -notmatch '^\s*(Reading|Writing|Verifying).*\d+ \(\d+ %\)' } | Write-Host
  if ($code -ne 0) { throw "esptool $($Arguments[0]) failed (exit $code)." }
  return $output
}

function Reset-Device { Invoke-Esptool @('chip-id') -Reset | Out-Null }

function Get-DeviceInfo {
  Write-Step 'Device'
  $output = Invoke-Esptool @('flash-id')
  $text = $output -join "`n"
  if ($text -notmatch 'ESP32-C3') { throw 'The connected chip is not an ESP32-C3.' }
  if ($text -notmatch 'MAC:\s*([0-9a-fA-F]{2}(:[0-9a-fA-F]{2}){5})') { throw 'Could not read the MAC address.' }
  $mac = $Matches[1].ToLower()
  $size = if ($text -match 'flash size:\s*(\d+)\s*MB') { [int]$Matches[1] } else { 0 }
  if ($size -ne 16) { throw "Expected 16 MB flash, esptool reports $size MB." }
  [pscustomobject]@{ Mac = $mac; FlashMB = $size; Folder = Join-Path $BackupDir ($mac -replace ':', '-') }
}

function Read-Flash([int64]$Offset, [int64]$Length, [string]$File) {
  Invoke-Esptool @('read-flash', (Format-Address $Offset), (Format-Address $Length), $File) | Out-Null
  if ((Get-Item $File).Length -ne $Length) { throw "Read of $(Format-Address $Offset) returned the wrong length." }
}

function Read-FlashBytes([int64]$Offset, [int64]$Length) {
  $file = [IO.Path]::GetTempFileName()
  try { Read-Flash $Offset $Length $file; return , ([IO.File]::ReadAllBytes($file)) }
  finally { Remove-Item $file -ErrorAction SilentlyContinue }
}

function Test-FlashMatches([int64]$Offset, [string]$File, [switch]$Reset) {
  Invoke-Esptool @('verify-flash', (Format-Address $Offset), $File) -Reset:$Reset | Out-Null
}

# --- Partition table and otadata -------------------------------------------

$PartitionTypes = @{ app = 0; data = 1 }
$PartitionSubtypes = @{
  app  = @{ factory = 0x00; test = 0x20 }
  data = @{ ota = 0x00; phy = 0x01; nvs = 0x02; coredump = 0x03; nvs_keys = 0x04; efuse = 0x05
            undefined = 0x06; esphttpd = 0x80; fat = 0x81; spiffs = 0x82; littlefs = 0x83 }
}

function ConvertFrom-SizeText([string]$Text) {
  $Text = $Text.Trim()
  if ($Text -match '^0x([0-9a-fA-F]+)$') { return [Convert]::ToInt64($Matches[1], 16) }
  if ($Text -match '^(\d+)([KkMm]?)$') {
    $value = [int64]$Matches[1]
    switch ($Matches[2].ToUpper()) { 'K' { return $value * 1KB } 'M' { return $value * 1MB } default { return $value } }
  }
  throw "Unrecognized size '$Text' in partitions.csv."
}

function Get-ExpectedPartitions {
  foreach ($line in Get-Content (Join-Path $root 'partitions.csv')) {
    if ($line -match '^\s*(#|$)') { continue }
    $fields = $line.Split(',') | ForEach-Object { $_.Trim() }
    $subtype = if ($fields[2] -match '^ota_(\d+)$') { 0x10 + [int]$Matches[1] }
               else { $PartitionSubtypes[$fields[1]][$fields[2]] }
    [pscustomobject]@{ Label = $fields[0]; Type = $PartitionTypes[$fields[1]]; Subtype = $subtype
                       Offset = ConvertFrom-SizeText $fields[3]; Size = ConvertFrom-SizeText $fields[4] }
  }
}

function ConvertFrom-PartitionTable([byte[]]$Bytes) {
  for ($i = 0; $i + 32 -le $Bytes.Length; $i += 32) {
    if ($Bytes[$i] -ne 0xAA -or $Bytes[$i + 1] -ne 0x50) { break }  # 0xEBEB (MD5) or erased ends the table
    [pscustomobject]@{
      Label = [Text.Encoding]::ASCII.GetString($Bytes, $i + 12, 16).TrimEnd([char]0)
      Type = $Bytes[$i + 2]; Subtype = $Bytes[$i + 3]
      Offset = [BitConverter]::ToUInt32($Bytes, $i + 4); Size = [BitConverter]::ToUInt32($Bytes, $i + 8)
    }
  }
}

function Format-Partition($p) {
  '{0,-10} type {1} subtype 0x{2:X2} at 0x{3:X6}, 0x{4:X} bytes' -f $p.Label, $p.Type, $p.Subtype, $p.Offset, $p.Size
}

function Test-PartitionLayout {
  Write-Step 'Partition table (0x8000)'
  $actual = @(ConvertFrom-PartitionTable (Read-FlashBytes 0x8000 0xC00))
  $expected = @(Get-ExpectedPartitions)
  $actual | ForEach-Object { Write-Host (Format-Partition $_) }
  $same = (($actual | ForEach-Object { Format-Partition $_ }) -join "`n") -eq
          (($expected | ForEach-Object { Format-Partition $_ }) -join "`n")
  if ($same) { Write-Host 'Matches partitions.csv.' -ForegroundColor Green }
  else { Write-Host 'Differs from partitions.csv.' -ForegroundColor Yellow }
  return $same
}

function Get-Crc32([byte[]]$Bytes, [uint64]$Seed) {
  # esp_rom_crc32_le(seed, ...): zlib CRC-32 continued from 'seed'.
  [uint64]$crc = (-bnot $Seed) -band 0xFFFFFFFFL
  foreach ($b in $Bytes) {
    $crc = $crc -bxor $b
    for ($k = 0; $k -lt 8; $k++) {
      $crc = if ($crc -band 1) { ($crc -shr 1) -bxor 0xEDB88320L } else { $crc -shr 1 }
    }
  }
  return (-bnot $crc) -band 0xFFFFFFFFL
}

# The bootloader boots ota_((seq - 1) % 2) for the highest valid otadata
# sequence; with none valid and no factory app it boots ota_0.
function Get-ActiveAppSlot([byte[]]$OtaData) {
  $best = $null
  foreach ($start in 0, 0x1000) {
    [uint64]$seq = [BitConverter]::ToUInt32($OtaData, $start)
    $state = [BitConverter]::ToUInt32($OtaData, $start + 24)
    [uint64]$crc = [BitConverter]::ToUInt32($OtaData, $start + 28)
    if ($seq -eq 0xFFFFFFFFL -or $state -eq 3 -or $state -eq 4) { continue }  # erased, INVALID, ABORTED
    if ($crc -ne (Get-Crc32 ([BitConverter]::GetBytes([uint32]$seq)) 0xFFFFFFFFL)) { continue }
    if ($null -eq $best -or $seq -gt $best) { $best = $seq }
  }
  if ($null -eq $best) { return 0 }
  return [int](($best - 1) % 2)
}

function Test-ActiveSlot {
  $slot = Get-ActiveAppSlot (Read-FlashBytes 0xE000 0x2000)
  Write-Host "Active app slot (otadata): ota_$slot"
  return $slot
}

# --- Images, backups and the deploy log ------------------------------------

function Test-AppImage([string]$File) {
  if (-not (Test-Path $File)) { throw "Image not found: $File. Build first (tools\x3.ps1 build)." }
  $bytes = [IO.File]::ReadAllBytes($File)
  if ($bytes.Length -gt $AppSize) { throw "Image is $($bytes.Length) bytes; the app slot holds $AppSize." }
  if ($bytes.Length -lt 24 -or $bytes[0] -ne 0xE9) { throw "$File is not an ESP application image." }
  $chip = [BitConverter]::ToUInt16($bytes, 12)
  if ($chip -ne $Esp32C3ChipId) { throw "$File is built for chip id $chip, not the ESP32-C3." }
  # esp_app_desc_t follows the image and first segment headers.
  if ($bytes.Length -lt 160 -or [BitConverter]::ToUInt32($bytes, 32) -ne 0xABCD5432L) {
    throw "$File is not an application image (no app description; a bootloader or merged image?)."
  }
  Write-Host ('Image {0}: {1:N0} bytes ({2:P1} of the app slot).' -f $File, $bytes.Length, ($bytes.Length / $AppSize))
}

function Get-Sha256([string]$File) { (Get-FileHash -Algorithm SHA256 $File).Hash.ToLower() }

function Get-BackupRecords([string]$Folder) {
  if (-not (Test-Path $Folder)) { return @() }
  Get-ChildItem $Folder -Filter '*.bin.json' | Sort-Object Name | ForEach-Object {
    $meta = Get-Content $_.FullName -Raw | ConvertFrom-Json
    $bin = $_.FullName -replace '\.json$', ''
    $meta | Add-Member File $bin -Force
    $meta
  }
}

function Test-BackupFile($Record) {
  (Test-Path $Record.File) -and ((Get-Item $Record.File).Length -eq $Record.length) -and
    ((Get-Sha256 $Record.File) -eq $Record.sha256)
}

function New-Backup($Device, [string]$Kind, [switch]$Reset) {
  $offset = if ($Kind -eq 'full') { 0 } else { $AppAddress }
  $length = if ($Kind -eq 'full') { $FlashSize } else { $AppSize }
  New-Item -ItemType Directory -Force $Device.Folder | Out-Null
  $name = if ($Kind -eq 'full') { 'full' } else { 'app0' }
  $file = Join-Path $Device.Folder ('{0}-{1:yyyyMMdd-HHmmss}.bin' -f $name, (Get-Date))
  Write-Step "Backup: $Kind ($(Format-Address $length) bytes at $(Format-Address $offset)) -> $file"
  Read-Flash $offset $length $file
  Write-Host 'Verifying the backup against the device...'
  Test-FlashMatches $offset $file -Reset:$Reset
  $last = Get-LastDeploy $Device
  [ordered]@{
    kind = $Kind; address = $offset; length = $length; mac = $Device.Mac
    created = (Get-Date).ToString('o'); sha256 = Get-Sha256 $file; verified = $true
    running = if ($last -and $Kind -eq 'app') { $last.commit } else { $null }
  } | ConvertTo-Json | Set-Content "$file.json"
  Write-Host "Backup verified: $file" -ForegroundColor Green
  return $file
}

function Get-GoldenBackup($Device) {
  Get-BackupRecords $Device.Folder | Where-Object { $_.kind -eq 'full' -and $_.verified } |
    Where-Object { Test-BackupFile $_ } | Select-Object -First 1
}

function Get-LastDeploy($Device) {
  $log = Join-Path $Device.Folder 'deploy-log.jsonl'
  if (-not (Test-Path $log)) { return $null }
  Get-Content $log | Where-Object { $_ } | Select-Object -Last 1 | ConvertFrom-Json
}

function Add-DeployLog($Device, [hashtable]$Entry) {
  New-Item -ItemType Directory -Force $Device.Folder | Out-Null
  $Entry['time'] = (Get-Date).ToString('o')
  $Entry['mac'] = $Device.Mac
  ([pscustomobject]$Entry | ConvertTo-Json -Compress) | Add-Content (Join-Path $Device.Folder 'deploy-log.jsonl')
}

function Confirm-Write([string]$Word, [string]$Summary) {
  Write-Host "`n$Summary" -ForegroundColor Yellow
  $typed = if ($ConfirmWord) { $ConfirmWord } else { Read-Host "Type $Word to write the device (anything else cancels)" }
  if ($typed -cne $Word) { throw 'Cancelled: nothing was written.' }
}

# --- Commands ---------------------------------------------------------------

function Show-Ports {
  $ports = @(Get-X3Ports)
  if (-not $ports) { Write-Host 'No serial ports. A sleeping X3 has none: press Power.' ; return }
  $ports | ForEach-Object { '{0,-6} {1} {2}' -f $_.Port, $(if ($_.X3) { 'X3? ' } else { '    ' }), $_.Name } | Write-Host
}

function Show-Info {
  $device = Get-DeviceInfo
  Write-Host "MAC $($device.Mac), $($device.FlashMB) MB flash"
  $null = Test-PartitionLayout
  $null = Test-ActiveSlot
  Reset-Device
  Show-Backups $device
}

function Show-Backups($Device) {
  Write-Step "Backups in $($Device.Folder)"
  $records = @(Get-BackupRecords $Device.Folder)
  if (-not $records) { Write-Host 'None. Make the golden backup: tools\x3-device.ps1 backup -Full' -ForegroundColor Yellow }
  foreach ($record in $records) {
    $ok = Test-BackupFile $record
    '{0,-5} {1}  {2}  {3}' -f $record.kind, (Split-Path -Leaf $record.File), $record.created,
      $(if ($ok) { 'OK' } else { 'MISSING OR CHANGED' }) | Write-Host
  }
  $last = Get-LastDeploy $Device
  if ($last) { Write-Host "Last write: $($last.action) $($last.commit) $($last.time)" }
}

function Show-AllBackups {
  if (-not (Test-Path $BackupDir)) { Write-Host "No backups yet in $BackupDir."; return }
  foreach ($folder in Get-ChildItem $BackupDir -Directory) {
    Show-Backups ([pscustomobject]@{ Mac = $folder.Name -replace '-', ':'; Folder = $folder.FullName })
  }
}

function Invoke-Backup {
  $device = Get-DeviceInfo
  $kind = if ($Full) { 'full' } else { 'app' }
  if ($kind -eq 'app' -and (Test-ActiveSlot) -ne 0) { Write-Host 'Note: the device boots ota_1; this backs up ota_0 at 0x10000.' -ForegroundColor Yellow }
  $null = New-Backup $device $kind -Reset
}

function Get-Record([string]$File) {
  if (-not $File) { throw 'Pass a backup or image file.' }
  $File = (Resolve-Path $File).Path
  if (Test-Path "$File.json") {
    $meta = Get-Content "$File.json" -Raw | ConvertFrom-Json
    $meta | Add-Member File $File -Force
    return $meta
  }
  $length = (Get-Item $File).Length
  $offset = if ($Address) { [Convert]::ToInt64(($Address -replace '^0x', ''), 16) }
            elseif ($length -eq $FlashSize) { 0 } else { $AppAddress }
  [pscustomobject]@{ File = $File; address = $offset; length = $length; mac = $null; kind = 'file' }
}

function Invoke-Verify {
  $record = Get-Record $Path
  $device = Get-DeviceInfo
  if ($record.mac -and $record.mac -ne $device.Mac) { Write-Host "Note: backup is from $($record.mac), device is $($device.Mac)." -ForegroundColor Yellow }
  Write-Step "Verify $($record.File) at $(Format-Address $record.address)"
  Test-FlashMatches $record.address $record.File -Reset
  Write-Host 'Flash matches the file.' -ForegroundColor Green
}

function Invoke-Flash([string]$File, [hashtable]$Meta) {
  Write-Step 'Image'
  Test-AppImage $File
  $device = Get-DeviceInfo
  $golden = Get-GoldenBackup $device
  if (-not $golden) {
    Reset-Device
    throw "No verified full backup for $($device.Mac) in $($device.Folder). Run: tools\x3-device.ps1 backup -Full"
  }
  Write-Host "Golden backup: $($golden.File)"
  if (-not (Test-PartitionLayout)) {
    Reset-Device
    throw 'The device partition table differs from partitions.csv; app-only flashing is untested there. Nothing was written.'
  }
  if ((Test-ActiveSlot) -ne 0) {
    Reset-Device
    throw 'The device boots ota_1, so an image at 0x10000 would not run. Nothing was written; see the deploy skill.'
  }
  $appBackup = New-Backup $device 'app'
  Confirm-Write 'FLASH' ("About to write {0} ({1:N0} bytes) to {2} on {3} (MAC {4}).`nPrevious app saved in {5}." -f
    $File, (Get-Item $File).Length, (Format-Address $AppAddress), (Get-DevicePort), $device.Mac, $appBackup)
  Write-Step 'Flash'
  Invoke-Esptool @('write-flash', '--flash-mode', 'keep', '--flash-freq', 'keep', '--flash-size', 'keep',
    (Format-Address $AppAddress), $File) | Out-Null
  Test-FlashMatches $AppAddress $File -Reset
  $Meta['action'] = 'flash'; $Meta['image'] = $File; $Meta['sha256'] = Get-Sha256 $File
  $Meta['size'] = (Get-Item $File).Length; $Meta['appBackup'] = $appBackup; $Meta['port'] = Get-DevicePort
  Add-DeployLog $device $Meta
  Write-Host "Flashed and verified; the X3 is restarting. Roll back with: tools\x3-device.ps1 restore `"$appBackup`"" -ForegroundColor Green
  if ($Seconds -gt 0) { Start-Sleep -Seconds 2; Invoke-Log }
}

function Get-CommitMeta([string]$Tree, [string]$SourceName) {
  $dirty = [bool](git -C $Tree status --porcelain --untracked-files=no)
  @{ source = $SourceName; commit = (git -C $Tree rev-parse --short HEAD); subject = (git -C $Tree log -1 --format=%s); dirty = $dirty }
}

function Find-BuildInput([string]$Explicit, [string[]]$Defaults, [string]$Option) {
  if ($Explicit) {
    if (-not (Test-Path -LiteralPath $Explicit -PathType Leaf)) { throw "$Option must name an existing file." }
    return (Resolve-Path -LiteralPath $Explicit).Path
  }
  foreach ($candidate in $Defaults) {
    if (Test-Path -LiteralPath $candidate) {
      if (-not (Test-Path -LiteralPath $candidate -PathType Leaf)) { throw "$Option default must be a file." }
      return (Resolve-Path -LiteralPath $candidate).Path
    }
  }
}

function Invoke-DeviceBuild([string]$Tree) {
  $shared = Join-Path $HOME 'x3-config'
  $wifi = Find-BuildInput $WifiConfig @((Join-Path $shared 'wifi_config.local.h'),
    (Join-Path $root 'src\wifi_config.local.h'), (Join-Path $BackupDir 'wifi_config.local.h')) '-WifiConfig'
  $custom = Find-BuildInput $Profile @((Join-Path $shared 'device_profile.json')) '-Profile'
  if (-not $wifi -and -not $AllowOpenWifi) {
    throw 'Wi-Fi config missing. Create x3-config\wifi_config.local.h under your user profile or pass -WifiConfig.'
  }
  if (-not $wifi) { Write-Host 'Using the open PICSimLabWifi network.' -ForegroundColor Yellow }
  $previousWifi = $env:X3_DEVICE_WIFI
  $previousProfile = $env:X3_DEVICE_PROFILE
  $previousOpen = $env:X3_DEVICE_ALLOW_OPEN_WIFI
  try {
    $env:X3_DEVICE_WIFI = $wifi
    $env:X3_DEVICE_PROFILE = $custom
    $env:X3_DEVICE_ALLOW_OPEN_WIFI = if ($AllowOpenWifi) { '1' } else { '0' }
    $step = if ($SkipTests) { 'build' } else { 'check' }
    Write-Step "tools\x3.ps1 $step (x3-device)"
    $ErrorActionPreference = 'Continue'  # build notes on stderr are not failures; the exit code is checked
    & (Get-PowerShellExe) -NoProfile -ExecutionPolicy Bypass -File (Join-Path $Tree 'tools\x3.ps1') $step -DeviceBuild 2>&1 |
      ForEach-Object { "$_" } | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "tools\x3.ps1 $step failed; nothing was flashed." }
  } finally {
    $env:X3_DEVICE_WIFI = $previousWifi
    $env:X3_DEVICE_PROFILE = $previousProfile
    $env:X3_DEVICE_ALLOW_OPEN_WIFI = $previousOpen
  }
}

function Get-DeployTree {
  $ErrorActionPreference = 'Continue'  # git progress on stderr is not a failure; exit codes are checked
  if ($Source -eq 'current') {
    if (git -C $root status --porcelain --untracked-files=no) { Write-Host 'Note: the build includes uncommitted changes in this checkout.' -ForegroundColor Yellow }
    return $root
  }
  $tree = Join-Path $root '.cache\deploy\main'
  Write-Step 'Fetching origin/main'
  git fetch --quiet origin main | Out-Host
  if ($LASTEXITCODE -ne 0) { throw 'git fetch failed.' }
  if (-not (Test-Path (Join-Path $tree '.git'))) {
    git worktree prune | Out-Host
    git worktree add --detach $tree origin/main 2>&1 | ForEach-Object { "$_" } | Out-Host
  } else {
    git -C $tree checkout --quiet --force --detach origin/main 2>&1 | ForEach-Object { "$_" } | Out-Host
    if ($LASTEXITCODE -eq 0) { git -C $tree clean -fdxq -e .pio | Out-Host }
  }
  if ($LASTEXITCODE -ne 0) { throw "Could not check out origin/main in $tree." }
  return $tree
}

function Get-PowerShellExe {
  $pwsh = Get-Command pwsh -ErrorAction SilentlyContinue
  if ($pwsh) { return $pwsh.Source }
  return (Get-Process -Id $PID).Path
}

function Invoke-Deploy {
  $tree = Get-DeployTree
  $meta = Get-CommitMeta $tree $Source
  Write-Host ("Deploying {0} {1} '{2}'{3}" -f $Source, $meta.commit, $meta.subject, $(if ($meta.dirty) { ' (with uncommitted changes)' } else { '' }))
  # Connect before the build: a Power wake keeps USB up for only about 30 s, and
  # the bootloader then holds the X3 awake for the whole build.
  $null = Get-DeviceInfo
  try { Invoke-DeviceBuild $tree }
  catch { Reset-Device; throw }
  $meta['tests'] = -not $SkipTests
  Invoke-Flash (Join-Path $tree '.pio\build\x3-device\firmware.bin') $meta
}

function Invoke-Restore {
  $record = Get-Record $Path
  $device = Get-DeviceInfo
  if ($record.mac -and $record.mac -ne $device.Mac) { throw "This backup is from $($record.mac); the device is $($device.Mac)." }
  if ($record.sha256 -and -not (Test-BackupFile $record)) { throw "$($record.File) no longer matches its recorded SHA-256." }
  if ($record.address + $record.length -gt $FlashSize) { throw 'The file does not fit in flash at that address.' }
  if ($record.address -ne 0 -and -not (Test-PartitionLayout)) {
    Reset-Device
    throw 'Partition table differs from partitions.csv: restore the full backup instead.'
  }
  Confirm-Write 'RESTORE' ("About to write {0} ({1:N0} bytes) to {2} on {3} (MAC {4})." -f
    $record.File, $record.length, (Format-Address $record.address), (Get-DevicePort), $device.Mac)
  Write-Step 'Restore'
  Invoke-Esptool @('write-flash', '--flash-mode', 'keep', '--flash-freq', 'keep', '--flash-size', 'keep',
    (Format-Address $record.address), $record.File) | Out-Null
  Test-FlashMatches $record.address $record.File -Reset
  Add-DeployLog $device @{ action = 'restore'; image = $record.File; commit = $record.running; port = Get-DevicePort }
  Write-Host 'Restored and verified; the X3 is restarting.' -ForegroundColor Green
}

function Invoke-Log {
  $port = Get-DevicePort
  New-Item -ItemType Directory -Force (Join-Path $root '.cache\device') | Out-Null
  $file = Join-Path $root ('.cache\device\serial-{0:yyyyMMdd-HHmmss}.log' -f (Get-Date))
  Write-Step "Serial log from $port for up to $Seconds s -> $file"
  $reader = @'
import sys, time, serial
port, seconds, path = sys.argv[1], float(sys.argv[2]), sys.argv[3]
end = time.time() + seconds
with open(path, "w", encoding="utf-8") as out:
    link = None
    while time.time() < end and link is None:
        try:
            link = serial.Serial(port, 115200, timeout=0.5)
        except serial.SerialException:
            time.sleep(0.5)
    if link is None:
        print("Port did not open."); sys.exit(0)
    try:
        while time.time() < end:
            line = link.readline().decode("utf-8", "replace").rstrip()
            if line:
                print(line, flush=True); out.write(line + "\n"); out.flush()
                if line.startswith("Sleeping for"):
                    print("(device went to deep sleep)"); break
    except (serial.SerialException, OSError):
        print("(port closed: the device restarted or went to sleep)")
'@
  $script = Join-Path $root '.cache\device\serial_reader.py'
  Set-Content -Path $script -Value $reader -Encoding ASCII
  & (Find-PioTool 'python') $script $port $Seconds $file
  $lines = if (Test-Path $file) { Get-Content $file } else { @() }
  Write-Step 'Log summary'
  $checks = [ordered]@{
    'Boot line'            = 'X3 landscape dashboard boot'
    'Wi-Fi connected'      = '^Wi-Fi connected'
    'Refresh complete'     = '^Refresh complete'
    'Screen refreshed'     = '^Display: refresh call completed'
    'Went to sleep'        = '^Sleeping for'
  }
  foreach ($name in $checks.Keys) {
    $hit = $lines | Where-Object { $_ -match $checks[$name] } | Select-Object -First 1
    '{0,-18} {1}' -f $name, $(if ($hit) { $hit } else { '-' }) | Write-Host
  }
  $problems = $lines | Where-Object { $_ -match 'Guru Meditation|panic|Backtrace|abort\(\)|error:|Brownout|Diagnostic halted' }
  if ($problems) { Write-Host "Problems:`n$($problems -join "`n")" -ForegroundColor Red }
}

# esptool, PlatformIO and the serial reader print non-ASCII progress bars and
# text; with their output captured, Python would otherwise encode it in the
# Windows code page and fail.
$previousPythonEncoding = $env:PYTHONIOENCODING
$env:PYTHONIOENCODING = 'utf-8'
try {
switch ($Command) {
  'ports' { Show-Ports }
  'info' { Show-Info }
  'backup' { Invoke-Backup }
  'backups' { Show-AllBackups }
  'verify' { Invoke-Verify }
  'flash' {
    $file = if ($Image) { $Image } else { Join-Path $root '.pio\build\x3-device\firmware.bin' }
    $meta = if (-not $Image) { Get-CommitMeta $root 'current' } else { @{ source = 'image' } }
    Invoke-Flash $file $meta
  }
  'deploy' { Invoke-Deploy }
  'build' { Invoke-DeviceBuild (Get-DeployTree) }
  'restore' { Invoke-Restore }
  'log' { Invoke-Log }
  'monitor' { & (Find-PioTool 'pio') device monitor --port (Get-DevicePort) --baud 115200 }
}
} finally {
  $env:PYTHONIOENCODING = $previousPythonEncoding
}
