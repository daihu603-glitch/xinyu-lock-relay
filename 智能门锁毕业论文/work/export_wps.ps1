$ErrorActionPreference = 'Stop'
$thesisDir = 'C:\Users\m1332\Desktop\xinyu\智能门锁毕业论文'
$docPath = Join-Path $thesisDir '基于ESP32-S3与Android的智能门锁系统设计与实现（具体数据补充版）.docx'
$pdfPath = Join-Path $thesisDir 'work\thesis-review.pdf'
$wps = $null
$thesisDoc = $null
try {
    $wps = New-Object -ComObject 'KWPS.Application'
    $wps.Visible = $false
    $wps.DisplayAlerts = 0
    $thesisDoc = $wps.Documents.Open($docPath, $false, $false)
    $thesisDoc.Fields.Update() | Out-Null
    foreach ($toc in $thesisDoc.TablesOfContents) { $toc.Update() | Out-Null }
    $thesisDoc.Repaginate() | Out-Null
    $thesisDoc.Fields.Update() | Out-Null
    $thesisDoc.Save() | Out-Null
    $pages = $thesisDoc.ComputeStatistics(2)
    $thesisDoc.ExportAsFixedFormat($pdfPath, 17) | Out-Null
    Write-Output "Pages: $pages"
    Write-Output "PDF: $pdfPath"
} finally {
    if ($null -ne $thesisDoc) { $thesisDoc.Close(0) | Out-Null; [void][Runtime.InteropServices.Marshal]::ReleaseComObject($thesisDoc) }
    if ($null -ne $wps) { $wps.Quit() | Out-Null; [void][Runtime.InteropServices.Marshal]::ReleaseComObject($wps) }
}
