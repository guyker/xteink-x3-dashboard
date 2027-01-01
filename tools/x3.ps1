<#
.SYNOPSIS
  Developer commands for the Xteink X3 dashboard.

.DESCRIPTION
  tools\x3.ps1 build              Build the firmware (pio run -e x3).
  tools\x3.ps1 test               Host C++ tests and Python digest tests.
  tools\x3.ps1 check              build, then test.
  tools\x3.ps1 capture [views]    Build, run in eink-qemu and save PNGs of the
                                  views (weather, outside, hourly, sport, surf,
                                  trends, prediction, markets, tech or all; default weather) to .cache\screens.
  tools\x3.ps1 emulate            Build and open the emulator window (arrows,
                                  Enter, Backspace, P for Power).
  tools\x3.ps1 compare -Baseline [views]
                                  Capture views (default all) as the baseline
                                  in .cache\screens\baseline.
  tools\x3.ps1 compare [views]    Capture again and compare with the baseline;
                                  diff images go to .cache\screens\diff.
  tools\x3.ps1 size [-Top N]      RAM, Flash and RTC memory use, the change
                                  since the last run, and the largest symbols.
  tools\x3.ps1 clean [-All]       Remove build output, test binaries and
                                  emulator images (-All: captures too).

  Options: -NoBuild skips the build for capture/emulate/compare; -Offline runs
  the emulator without network; -Battery <percent> sets the emulated charge;
  -Out <dir> changes the capture folder. The emulator needs EINK_QEMU set to
  an eink-qemu checkout (see README "Run in the X3 emulator").

  Nothing here touches a physical device.
#>
[CmdletBinding()]
param(
  [Parameter(Position = 0)]
  [ValidateSet('build', 'test', 'check', 'capture', 'emulate', 'compare', 'size', 'clean')]
  [string]$Command = 'check',
  [Parameter(Position = 1, ValueFromRemainingArguments)]
  [string[]]$Views,
  [switch]$NoBuild,
  [switch]$Offline,
  [switch]$Live,  # The default; lets tasks pass an explicit choice.
  [int]$Battery = -1,
  [string]$Out,
  [switch]$Baseline,
  [int]$Top = 15,
  [switch]$All,
  [switch]$DeviceBuild
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

function Find-Pio {
  $pio = Get-Command pio -ErrorAction SilentlyContinue
  if ($pio) { return $pio.Source }
  $penv = Join-Path $HOME '.platformio\penv\Scripts\pio.exe'
  if (Test-Path $penv) { return $penv }
  throw 'PlatformIO not found: install PlatformIO Core or the pioarduino extension.'
}

function Invoke-Build {
  $environment = if ($DeviceBuild -and $Command -in @('build', 'check')) { 'x3-device' } else { 'x3' }
  & (Find-Pio) run -e $environment
  if ($LASTEXITCODE -ne 0) { throw 'Firmware build failed.' }
}

function Invoke-Tests {
  python tools\weather_codes.py
  if ($LASTEXITCODE -ne 0) { throw 'Weather catalog generation failed.' }
  python tools\wake_schedule.py
  if ($LASTEXITCODE -ne 0) { throw 'Wake schedule generation failed.' }
  New-Item -ItemType Directory -Force .cache\host-tests | Out-Null
  $failed = @()
  foreach ($test in Get-ChildItem tests\*_test.cpp) {
    $exe = Join-Path .cache\host-tests ($test.BaseName + '.exe')
    & g++ -std=c++17 -Wall -Wextra $test.FullName -o $exe
    if ($LASTEXITCODE -eq 0) { & $exe }
    if ($LASTEXITCODE -ne 0) { $failed += $test.Name; Write-Host "FAIL $($test.Name)" -ForegroundColor Red }
    else { Write-Host "PASS $($test.Name)" }
  }
  foreach ($test in Get-ChildItem tests\*_test.py) {
    python $test.FullName
    if ($LASTEXITCODE -ne 0) { $failed += $test.Name; Write-Host "FAIL $($test.Name)" -ForegroundColor Red }
    else { Write-Host "PASS $($test.Name)" }
  }
  if ($failed) { throw "Failed: $($failed -join ', ')" }
  Write-Host 'All tests passed.' -ForegroundColor Green
}

function Get-EmulatorArgs {
  $extra = @()
  if ($Offline) { $extra += '--offline' }
  if ($Battery -ge 0) { $extra += @('--battery', $Battery) }
  return $extra
}

function Invoke-Capture([string[]]$Names, [string]$Folder) {
  $arguments = @('tools\emulator.py', 'capture') + $Names + (Get-EmulatorArgs)
  if ($Folder) { $arguments += @('--out', $Folder) }
  python @arguments
  if ($LASTEXITCODE -ne 0) { throw 'Capture failed.' }
}

function Invoke-Compare {
  $screens = Join-Path $root '.cache\screens'
  $base = Join-Path $screens 'baseline'
  $current = Join-Path $screens 'current'
  $names = if ($Views) { $Views } else { @('all') }
  if (-not $Baseline -and -not (Test-Path (Join-Path $base '*.png'))) {
    throw "No baseline yet. Run 'tools\x3.ps1 compare -Baseline' before making the change."
  }
  if (-not $NoBuild) { Invoke-Build }
  $target = if ($Baseline) { $base } else { $current }
  # A partial baseline (-Baseline sport) keeps the other views' baseline screens.
  $partialBaseline = $Baseline -and $Views -and ($Views -notcontains 'all')
  if ((Test-Path $target) -and -not $partialBaseline) { Remove-Item (Join-Path $target '*.png') }
  Invoke-Capture $names $target
  if ($Baseline) {
    Write-Host "Baseline saved in .cache\screens\baseline. Make your change, then run 'tools\x3.ps1 compare'."
    return
  }
  $diff = Join-Path $screens 'diff'
  if (Test-Path $diff) { Remove-Item (Join-Path $diff '*.png') }
  python tools\emulator.py diff $base $current --out $diff
  if ($LASTEXITCODE -ne 0) { throw 'Compare failed.' }
  if (-not $Offline) {
    Write-Host 'Live data: the clock, weather and digests change between runs, so some differences are expected. Use -Offline on both runs for a stable comparison.'
  }
}

function Invoke-Size {
  $output = & (Find-Pio) run -e x3 2>&1
  if ($LASTEXITCODE -ne 0) { $output | Write-Host; throw 'Build failed.' }
  $usage = @{}
  foreach ($line in $output) {
    if ("$line" -match '^(RAM|Flash):.*used (\d+) bytes from (\d+)') {
      $usage[$Matches[1]] = [pscustomobject]@{ Used = [int64]$Matches[2]; Total = [int64]$Matches[3] }
    }
  }
  $bin = Join-Path $HOME '.platformio\packages\toolchain-riscv32-esp\bin'
  $elf = '.pio\build\x3\firmware.elf'
  $rtc = 0
  foreach ($line in & (Join-Path $bin 'riscv32-esp-elf-size.exe') -A $elf) {
    if ($line -match '^\.rtc\S*\s+(\d+)\s') { $rtc += [int64]$Matches[1] }
  }
  $usage['RTC'] = [pscustomobject]@{ Used = $rtc; Total = 8192 }

  $last = Join-Path $root '.cache\size-last.json'
  $previous = if (Test-Path $last) { Get-Content $last -Raw | ConvertFrom-Json } else { $null }
  Write-Host ''
  foreach ($name in 'Flash', 'RAM', 'RTC') {
    $item = $usage[$name]
    if (-not $item) { continue }
    $delta = ''
    if ($previous -and $previous.$name) {
      $change = $item.Used - [int64]$previous.$name
      $delta = if ($change) { '  ({0:+#,0;-#,0} bytes since last run)' -f $change } else { '  (unchanged)' }
    }
    '{0,-6}{1,10:N0} of {2,10:N0} bytes  {3,5:P1}{4}' -f $name, $item.Used, $item.Total,
      ($item.Used / $item.Total), $delta | Write-Host
  }
  @{ Flash = $usage['Flash'].Used; RAM = $usage['RAM'].Used; RTC = $rtc } |
    ConvertTo-Json | Set-Content $last

  $symbols = foreach ($line in & (Join-Path $bin 'riscv32-esp-elf-nm.exe') -S -C --size-sort -r $elf) {
    if ($line -notmatch '^([0-9a-f]{8}) ([0-9a-f]{8}) (\w) (.+)$') { continue }
    $address = [Convert]::ToInt64($Matches[1], 16)
    $area = switch ($address) {
      { $_ -ge 0x50000000 -and $_ -lt 0x50002000 } { 'RTC'; break }
      { $_ -ge 0x42000000 -or ($_ -ge 0x3C000000 -and $_ -lt 0x3D000000) } { 'Flash'; break }
      { $_ -ge 0x3FC80000 -and $_ -lt 0x40400000 } { 'RAM'; break }
      default { $null }
    }
    if ($area) {
      [pscustomobject]@{ Area = $area; Size = [Convert]::ToInt64($Matches[2], 16); Address = $address; Name = $Matches[4] }
    }
  }
  $symbols = $symbols | Sort-Object Area, Address, Name -Unique
  foreach ($area in 'Flash', 'RAM', 'RTC') {
    $count = if ($area -eq 'RTC') { 50 } else { $Top }
    Write-Host "`nLargest $area symbols:"
    $symbols | Where-Object Area -eq $area | Sort-Object Size -Descending | Select-Object -First $count |
      ForEach-Object { '{0,9:N0}  {1}' -f $_.Size, $_.Name } | Write-Host
  }
}

function Invoke-Clean {
  & (Find-Pio) run -e x3 -t clean | Out-Null
  if ($LASTEXITCODE -ne 0) { throw 'pio clean failed.' }
  Write-Host 'Removed .pio\build\x3 (pio clean).'
  $paths = @('.cache\host-tests', '.cache\emu', 'emu', 'src\weather_codes_generated.h',
             'src\wake_schedule_generated.h')
  if ($All) { $paths += '.cache\screens', '.cache\size-last.json' }
  foreach ($path in $paths) {
    if (-not (Test-Path $path)) { continue }
    try {
      Remove-Item -Recurse -Force $path -ErrorAction Stop
      Write-Host "Removed $path."
    } catch {
      Write-Warning "Kept $path`: in use (is an emulator still running?)."
    }
  }
}

switch ($Command) {
  'build' { Invoke-Build }
  'test' { Invoke-Tests }
  'check' { Invoke-Build; Invoke-Tests }
  'capture' {
    if (-not $NoBuild) { Invoke-Build }
    Invoke-Capture $Views $Out
  }
  'emulate' {
    if (-not $NoBuild) { Invoke-Build }
    $arguments = @('tools\emulator.py', 'run') + (Get-EmulatorArgs)
    python @arguments
  }
  'compare' { Invoke-Compare }
  'size' { Invoke-Size }
  'clean' { Invoke-Clean }
}
