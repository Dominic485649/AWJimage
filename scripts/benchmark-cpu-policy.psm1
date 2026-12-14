Set-StrictMode -Version Latest

function Assert-AwjBenchmarkCpuRows {
    param([Parameter(Mandatory)][AllowEmptyCollection()][object[]]$Rows)
    foreach ($row in $Rows) {
        foreach ($name in @('visual_quality_gpu_requested', 'visual_quality_gpu_used')) {
            $property = $row.PSObject.Properties[$name]
            if ($null -ne $property -and [string]$property.Value -notin @('false', '0')) {
                throw "cpu-search 的旧版摘要仍请求或使用 GPU：$name=$($property.Value)"
            }
        }
        $path = $row.PSObject.Properties['visual_quality_gpu_path']
        if ($null -ne $path -and [string]$path.Value -notin @('cpu-disabled', 'not-requested')) {
            throw "cpu-search 的旧版指标路径不是固定 CPU：$($path.Value)"
        }
    }
}

function Get-AwjBenchmarkSummaryPath {
    param([Parameter(Mandatory)][string]$OutputDirectory)
    # 兼容旧版及 FFmpeg 对照的 summary.csv；拒绝两个报告并存时猜测来源。
    $candidates = @(
        (Join-Path $OutputDirectory 'log/summery.csv'),
        (Join-Path $OutputDirectory 'summary.csv')
    )
    $found = @($candidates | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf })
    if ($found.Count -ne 1) {
        throw "基准输出必须恰有一份 CSV 报告，实际为 $($found.Count)：$OutputDirectory"
    }
    return $found[0]
}

Export-ModuleMember -Function Assert-AwjBenchmarkCpuRows, Get-AwjBenchmarkSummaryPath
