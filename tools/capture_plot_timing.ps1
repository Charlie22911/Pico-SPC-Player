# Capture only numeric plot records from a diagnostic build. No commands are sent.
param(
    [string]$Port,
    [ValidateRange(1, 300)][int]$Seconds = 15,
    [string]$OutputPath = "plot-timing.csv"
)
$ErrorActionPreference = "Stop"
if (!$Port) {
    $devices = @(Get-PnpDevice -Class Ports -PresentOnly | Where-Object {
        $_.InstanceId -match '^USB\\VID_2E8A&PID_000[9A](&|\\)' -and
        $_.FriendlyName -match '\((COM\d+)\)'
    } | ForEach-Object { $Matches[1] })
    if ($devices.Count -ne 1) { throw "Connect one Pico USB CDC device or specify -Port COMx." }
    $Port = $devices[0]
}
$serial = [System.IO.Ports.SerialPort]::new($Port, 115200)
$serial.ReadTimeout = 250
$serial.DtrEnable = $true
$rows = [System.Collections.Generic.List[string]]::new()
$health = [System.Collections.Generic.List[string]]::new()
try {
    $serial.Open()
    $timer = [System.Diagnostics.Stopwatch]::StartNew()
    while ($timer.Elapsed.TotalSeconds -lt $Seconds) {
        try { $line = $serial.ReadLine().Trim() }
        catch [System.TimeoutException] { continue }
        if ($line -match '^D(,[0-9]+){16}$') {
            $health.Add($line.Substring(2))
            continue
        }
        if ($line -match '^P(,[0-9]+){9}$') { $line += ',,' }
        if ($line -match '^P(,[0-9]+){9}(,[0-9]*){2}$') { $rows.Add($line.Substring(2)) }
    }
} finally {
    $serial.Dispose()
}
if ($health.Count) {
    $healthPath = [System.IO.Path]::ChangeExtension($OutputPath, 'health.csv')
    $columns = 'screen,generation,silence_frames,underruns,dma_late,min_buffer,render_max_us,last_underrun_screen,last_underrun_generation,last_underrun_ms,spectrum_input_full,spectrum_low_audio,spectrum_pending_full,missing_rows,dark_rows,interval'
    @($columns; $health) | Set-Content -LiteralPath $healthPath -Encoding ascii
    $health[-1] | ConvertFrom-Csv -Header ($columns.Split(','))
    if (!$rows.Count) { return }
}
if (!$rows.Count) { throw "No plot records. Start playback and leave a live plot visible." }
$header = 'sequence,screen,mode,period_us,phase_us,tx_us,wait_us,gap_us,underruns,width,native'
@($header; $rows) | Set-Content -LiteralPath $OutputPath -Encoding ascii
$rows | ConvertFrom-Csv -Header ($header.Split(',')) | Group-Object screen,mode,width,native | ForEach-Object {
    $gaps = @($_.Group | Where-Object { [int]$_.gap_us -gt 0 } |
        ForEach-Object { [int]$_.gap_us } | Sort-Object)
    if ($gaps.Count) {
        [pscustomobject]@{
            ScreenModeWidthNative = $_.Name
            Records = $_.Count
            Hz = [math]::Round(1000000 / ($gaps | Measure-Object -Average).Average, 2)
            P95GapUs = $gaps[[math]::Floor(($gaps.Count - 1) * 0.95)]
            MaxGapUs = $gaps[-1]
            UnderrunDelta = [int]$_.Group[-1].underruns - [int]$_.Group[0].underruns
        }
    }
}
