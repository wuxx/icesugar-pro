<#
    iCESugar-Pro SDRAM test runner (Windows side).
    Target board: iCESugar-Pro v1.3 with LFE5U-25F-6BG256C.

    The board shows the verdict on its RGB LED:
        GREEN (ball A11 / PT53A) blinking = PASS
        RED   (ball B11 / PT49A) blinking = FAIL
    BLUE (ball A12 / PT53B) is lit while the test is running.

    1. Program the bitstream into the board
         - Method daplink (default): copy the .bit to the iCELink DAPLink virtual disk
         - Method icesprog           : icesprog.exe -w <file> (JTAG / SPI flash)
    2. Capture the USB-CDC serial output (iCELink CDC -> FPGA UART, balls B9/A9)
    3. Report PASS/FAIL and save the log next to the bitstream.

    The serial port is opened BEFORE programming so that the boot log of the
    freshly configured FPGA is not missed.

    Usage:
       .\flash_and_test.ps1 -Bit platform_icesugar_pro.bit
       .\flash_and_test.ps1 -Bit platform_icesugar_pro.bit -Method icesprog
       .\flash_and_test.ps1 -Bit platform_icesugar_pro.bit -NoFlash
       .\flash_and_test.ps1 -NoFlash -WaitReset
       .\flash_and_test.ps1 -NoFlash -ConsoleCmd "sdramtest"

    Exit code: 0 = PASS, 1 = FAIL, 2 = error (no board / no output / timeout)
#>
param(
    [string]$Bit        = "platform_icesugar_pro.bit",
    [ValidateSet("daplink", "icesprog")]
    [string]$Method     = "daplink",
    [string]$ComPort    = "auto",
    [int]   $Baud       = 115200,
    [int]   $TimeoutSec = 180,
    [string]$LogFile    = "",
    [string]$Icesprog   = "F:\private\icesugar-private\factory\test-pmod-camera\icesprog.exe",
    [string]$DapDrive   = "H:",
    [string]$ConsoleCmd = "",
    [switch]$NoFlash,
    [switch]$WaitReset
)

$ErrorActionPreference = "Stop"

# Auto-detect the iCELink (DAPLink) CDC serial port: VID_1D50 / PID_602B / MI_01.
if ($ComPort -eq "auto") {
    $dev = Get-CimInstance Win32_SerialPort -ErrorAction SilentlyContinue |
        Where-Object { $_.PNPDeviceID -like "*VID_1D50&PID_602B*MI_01*" } |
        Select-Object -First 1
    if ($dev) { $ComPort = $dev.DeviceID }
}

if ($WaitReset) {
    # The board is already flashed: the operator presses the RST button on the
    # iCELink, the FPGA reloads from the SPI flash and the test runs again.
    if ([string]::IsNullOrEmpty($LogFile)) { $LogFile = Join-Path $PSScriptRoot "sdram_test_log.txt" }
    Write-Host "=== iCESugar-Pro SDRAM test (wait for reset) ==="
    Write-Host "Serial    : $ComPort @ $Baud"
    Write-Host "Log       : $LogFile"
    Write-Host ""
} else {
    if (-not (Test-Path -LiteralPath $Bit)) { Write-Host "ERROR: bitstream not found: $Bit"; exit 2 }
    $Bit = (Resolve-Path -LiteralPath $Bit).Path
    if ([string]::IsNullOrEmpty($LogFile)) {
        $LogFile = Join-Path (Split-Path -Parent $Bit) "sdram_test_log.txt"
    }

    Write-Host "=== iCESugar-Pro SDRAM test ==="
    Write-Host "Bitstream : $Bit"
    Write-Host "Method    : $Method"
    Write-Host "Serial    : $ComPort @ $Baud"
    Write-Host "Log       : $LogFile"
    Write-Host ""
}

# --- serial port -------------------------------------------------------------------------------
$port = New-Object System.IO.Ports.SerialPort $ComPort, $Baud, "None", 8, "One"
$port.ReadTimeout = 200
$port.NewLine = "`n"
$opened = $false
for ($i = 0; $i -lt 60; $i++) {
    try { $port.Open(); $opened = $true; break }
    catch { Start-Sleep -Milliseconds 500 }
}
if (-not $opened) { Write-Host "ERROR: cannot open $ComPort (in use by another program, or board not present)"; exit 2 }

$sb = New-Object System.Text.StringBuilder

function Read-Serial([int]$Seconds) {
    $deadline = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $deadline) {
        try {
            $data = $port.ReadExisting()
            if ($data.Length -gt 0) {
                [void]$sb.Append($data)
                Write-Host -NoNewline $data
            }
        } catch { }
        if ($sb.ToString() -match "SDRAM TEST RESULT") { return }
        Start-Sleep -Milliseconds 100
    }
}

# --- program ----------------------------------------------------------------------------------
if (-not $NoFlash -and -not $WaitReset) {
    if ($Method -eq "daplink") {
        if (-not (Test-Path $DapDrive)) { Write-Host "ERROR: DAPLink drive $DapDrive not found"; exit 2 }
        Write-Host "--- programming via DAPLink ($DapDrive) ---"
        Copy-Item -LiteralPath $Bit -Destination (Join-Path $DapDrive "top.bit") -Force
        Start-Sleep -Seconds 3
    } else {
        if (-not (Test-Path $Icesprog)) { Write-Host "ERROR: icesprog not found: $Icesprog"; exit 2 }
        Write-Host "--- programming via icesprog ---"
        & $Icesprog -w $Bit
        if ($LASTEXITCODE -ne 0) { Write-Host "ERROR: icesprog failed ($LASTEXITCODE)"; exit 2 }
    }
}

# --- capture ----------------------------------------------------------------------------------
Write-Host ""
if ($WaitReset) {
    Write-Host "--- waiting for the board to reset (press the RST button on the iCELink) ---"
    Write-Host "    the FPGA reloads from the SPI flash and the SDRAM test runs again automatically."
}
if ($ConsoleCmd -ne "") {
    Write-Host "--- sending console command: $ConsoleCmd ---"
    $port.Write($ConsoleCmd + "`r")
    Start-Sleep -Milliseconds 500
}
Write-Host "--- waiting for the SDRAM test result ---"
Read-Serial -Seconds $TimeoutSec
$port.Close()

$log = $sb.ToString()
Set-Content -LiteralPath $LogFile -Value $log -Encoding UTF8

Write-Host ""
Write-Host "=== RESULT ==="
if ($log -match "SDRAM TEST RESULT: PASS") {
    Write-Host "PASS  (log: $LogFile)"
    exit 0
} elseif ($log -match "SDRAM TEST RESULT: FAIL") {
    Write-Host "FAIL  (log: $LogFile)"
    exit 1
} else {
    Write-Host "NO RESULT (timeout or no serial output)  (log: $LogFile)"
    exit 2
}
