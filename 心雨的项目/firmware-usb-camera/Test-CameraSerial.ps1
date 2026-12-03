param(
    [Parameter(Mandatory=$true, ParameterSetName='Serial')]
    [ValidatePattern('^COM[1-9][0-9]*$')][string]$Port,
    [Parameter(ParameterSetName='Serial')]
    [ValidateRange(1, 3600)][int]$Seconds = 90,
    [Parameter(Mandatory=$true, ParameterSetName='Replay')]
    [string]$LogPath,
    [string]$OutputDirectory = (Join-Path $PWD.Path 'camera-acceptance')
)

$ErrorActionPreference = 'Stop'
if ($PSCmdlet.ParameterSetName -eq 'Replay') {
    $LogPath = (Resolve-Path -LiteralPath $LogPath).ProviderPath
}
$runName = (Get-Date -Format 'yyyyMMdd-HHmmss-fff') + '-' + [guid]::NewGuid().ToString('N').Substring(0, 8)
$run = New-Item -ItemType Directory -Path (Join-Path $OutputDirectory $runName) -Force
$evidencePath = Join-Path $run.FullName 'camera-events.log'
$reportPath = Join-Path $run.FullName 'report.txt'
$captureError = ''
if ($PSCmdlet.ParameterSetName -eq 'Serial') {
    $LogPath = Join-Path $run.FullName 'serial.log'
    $serial = [System.IO.Ports.SerialPort]::new($Port, 115200, 'None', 8, 'One')
    $serial.Encoding = [System.Text.Encoding]::UTF8
    $serial.DtrEnable = $false
    $serial.RtsEnable = $false
    $writer = [System.IO.StreamWriter]::new($LogPath, $false, [System.Text.UTF8Encoding]::new($false))
    try {
        $writer.AutoFlush = $true
        $serial.Open()
        Write-Host "正在采集 $Port / UART0 115200 8N1，共 $Seconds 秒。原始日志 $LogPath"
        Write-Host '现在可复位开发板。看到第二屏预览后拔出摄像头，等待数秒再插回，并留出至少 25 秒观察恢复。'
        $timer = [System.Diagnostics.Stopwatch]::StartNew()
        while ($timer.Elapsed.TotalSeconds -lt $Seconds) {
            $chunk = $serial.ReadExisting()
            if ($chunk.Length) {
                $writer.Write($chunk)
                Write-Host -NoNewline $chunk
            }
            Start-Sleep -Milliseconds 100
        }
        $writer.Write($serial.ReadExisting())
    } catch {
        $captureError = $_.Exception.Message
    } finally {
        $writer.Dispose()
        $serial.Dispose()
    }
}

$observed = @{}
$warnings = [ordered]@{}
$disconnects = 0
$recoveries = 0
$awaitingReconnect = $false
$reconnectStarted = $false
$reconnectReports = 0
$lineNumber = 0
$evidence = [System.IO.StreamWriter]::new($evidencePath, $false, [System.Text.Encoding]::UTF8)
try {
    foreach ($raw in [System.IO.File]::ReadLines($LogPath)) {
        $lineNumber++
        $line = $raw -replace '\x1B\[[0-?]*[ -/]*[@-~]', ''
        if ($line -match 'LOCK: (Reset reason:|Previous reset: brownout)') {
            $awaitingReconnect = $false
            $reconnectStarted = $false
            $evidence.WriteLine(('{0}: {1}' -f $lineNumber, $line))
            continue
        }
        if ($line -notmatch '\b[IEWDVI]\s+\(\s*\d+\)\s+(?:camera|LOCK|lock_ble|usb_face): (?<message>.+)$') {
            continue
        }
        $message = $Matches.message.TrimEnd()
        if ($line -match '\bLOCK:' -and $message -notlike 'Camera preview unavailable:*') { continue }
        $reference = 'L{0} {1}' -f $lineNumber, $message
        $evidence.WriteLine(('{0}: {1}' -f $lineNumber, $line))
        $warning = ''
        switch -Regex ($message) {
            '^BLE unlock advertising$' { $observed.Bluetooth = $reference }
            '^USB face worker ready;' { $observed.Face = $reference }
            '^(NimBLE unavailable|GATT registration failed|Advertising failed|USB face engine unavailable):' {
                $warning = '蓝牙或人脸初始化异常'
            }
            '^UVC device address=\d+ stream=\d+ available_formats=\d+$' { $observed.Enumeration = $reference }
            '^Camera format=\d+ \d+x\d+ default FPS=\d+\.\d+$' { $observed.Format = $reference }
            '^Camera stream start: ESP_OK$' {
                $reconnectStarted = $awaitingReconnect
                $reconnectReports = 0
            }
            '^Negotiated MJPEG \d+x\d+ at \d+\.\d+ FPS; LCD limit \d+ FPS$' { $observed.Mode = $reference }
            '^Preview rendered (\d+) frames in last report interval$' {
                $hasFrames = [long]$Matches[1] -gt 0
                if ($hasFrames) {
                    if (!$observed.FirstFrame) { $observed.FirstFrame = $reference }
                    $observed.Refresh = $reference
                } else { $warning = '零帧统计' }
                if ($reconnectStarted) {
                    # The first report can include frames accumulated before unplugging.
                    $reconnectReports++
                    if ($reconnectReports -ge 2 -and $hasFrames) {
                        $recoveries++
                        $observed.Recovery = $reference
                        $awaitingReconnect = $false
                        $reconnectStarted = $false
                    }
                }
            }
            '^Camera disconnected$' {
                $disconnects++
                $awaitingReconnect = $true
                $reconnectStarted = $false
            }
            '^No usable camera frames for 5 seconds; reopening stream$' {
                $reconnectStarted = $false
                $warning = '无帧超时并重开流'
            }
            '^Camera or requested mode unavailable; retry camera default interval$' {
                $observed.Fallback = $reference
            }
            '^UVC open .* MJPEG:' { $warning = '开流未成功（初始未插入时也会出现）' }
            '^Camera stream start: (?!ESP_OK$)' { $warning = '启动流失败' }
            '^MJPEG decode failed:' { $warning = 'JPEG 解码失败' }
            '^Camera USB transfer:' { $warning = 'USB 传输异常' }
            '^Camera frame exceeds' { $warning = 'JPEG 帧超出缓冲限制' }
            '^Preview LCD transfer failed' { $warning = '第二屏传输失败，预览停止' }
            '^Camera stream close failed' { $warning = '关闭流失败，预览停止' }
            '^(PSRAM unavailable|Camera preview unavailable:)' { $warning = '预览初始化异常' }
        }
        if ($warning) {
            if (!$warnings.Contains($warning)) {
                $warnings[$warning] = @{ Count = 0; Last = '' }
            }
            $warnings[$warning].Count++
            $warnings[$warning].Last = $reference
        }
    }
} finally {
    $evidence.Dispose()
}

$report = @(
    'USB 摄像头门锁串口验收'
    "原始日志：$LogPath"
    "相关日志（含原始行号）：$evidencePath"
    '通过项表示本次日志中出现了对应证据。'
    ''
    '通过项'
    $(if ($observed.Bluetooth) { "  固件已开始蓝牙广播：$($observed.Bluetooth)" })
    $(if ($observed.Face) { "  USB 人脸识别任务已启动：$($observed.Face)" })
    $(if ($observed.Enumeration) { "  UVC 枚举：$($observed.Enumeration)" })
    $(if ($observed.Format) { "  描述符格式（最后一条）：$($observed.Format)" })
    $(if ($observed.Mode) { "  MJPEG 模式协商：$($observed.Mode)" })
    $(if ($observed.FirstFrame) { "  首次可用帧证据（首次正数统计）：$($observed.FirstFrame)" })
    $(if ($observed.Refresh) { "  第二屏刷新（最近正数统计，固件完成传输）：$($observed.Refresh)" })
    $(if ($recoveries) { "  拔插后恢复刷新 $recoveries 次：$($observed.Recovery)" })
    $(if (!$observed.Bluetooth -and !$observed.Face -and !$observed.Enumeration -and
           !$observed.Format -and !$observed.Mode -and !$observed.FirstFrame) { '  暂无正向证据。' })
    ''
    '待检查项'
    $(if ($captureError) { "  串口采集异常，以下结果仅依据已保存的数据：$captureError" })
    $(if (!$lineNumber) { '  未收到日志，检查 COM、UART0 接线和板上电状态。' })
    $(if (!$observed.Enumeration -or !$observed.Format) { '  枚举或格式明细未齐，开启采集后复位或重插，检查摄像头供电、USB 接线及 Full-Speed 支持。' })
    $(if (!$observed.Mode) { '  未见协商成功，核对摄像头支持的 MJPEG 分辨率和帧率。' })
    $(if (!$observed.FirstFrame) { '  未见正数帧统计，首帧和第二屏刷新待确认。稳定预览时应留出至少一个约 10 秒的统计区间。' })
    $(if (!$disconnects) { '  未见活动流断开，拔插恢复待实测。' }
      elseif ($recoveries -lt $disconnects) { "  见到 $disconnects 次断开，其中 $recoveries 次有恢复证据。重插后留出至少 25 秒，确认是否重新开流及刷新。" })
    $(if ($observed.Fallback) { "  固件尝试摄像头默认帧间隔：$($observed.Fallback)" })
    $(foreach ($label in $warnings.Keys) {
        "  $label，出现 $($warnings[$label].Count) 次。最近：$($warnings[$label].Last)"
    })
    $(if (!$warnings.Contains('无帧超时并重开流')) {
        '  未观察到明确的 5 秒无帧超时日志。连续坏帧也可能导致重开，结合解码错误和后续开流判断。'
    })
    '  现场确认第二屏显示实时画面，检查颜色、方向和位置。区间帧数无法用于测量首帧延迟。'
)
$report | Set-Content -LiteralPath $reportPath -Encoding UTF8
Write-Output $report
Write-Output "报告：$reportPath"
if ($captureError) { throw "串口采集未完整结束。报告已保存到 $reportPath" }

