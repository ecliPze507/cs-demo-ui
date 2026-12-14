# The setup action posts hit rates. A cold cache is fine, but a build with no cacheable requests isn't.
$report = sccache --show-stats --stats-format=json | ConvertFrom-Json
$stats = $report.stats
if ($LASTEXITCODE -or -not $stats) {
    Write-Output '::warning::Could not read sccache statistics.'
} elseif (-not $stats.requests_executed) {
    Write-Output '::warning::sccache processed no cacheable compilations. Check the MSBuild wrapper and per-file /Fo settings.'
} elseif ($stats.cache_errors.counts.'C/C++' -or $stats.cache_read_errors -or $stats.cache_write_errors -or $stats.cache_timeouts) {
    Write-Output '::warning::sccache reported cache errors or timeouts. See the job summary.'
}
