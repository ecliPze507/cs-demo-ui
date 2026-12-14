if (-not $env:SCCACHE_GHA_ENABLED) { return }

try {
    $report = sccache --show-stats --stats-format=json | ConvertFrom-Json
    $stats = $report.stats
    if ($LASTEXITCODE -or -not $stats) { throw 'Missing statistics' }
    $hits = [int]$stats.cache_hits.counts.'C/C++'
    $summary = "C++ cache hits: $hits/$($stats.requests_executed)"
    Write-Output $summary
    "## Compiler cache`n`n$summary`n" >> $env:GITHUB_STEP_SUMMARY
    $details = sccache --show-stats
    if ($LASTEXITCODE) { throw 'Missing details' }
    @('```text') + $details + @('```') >> $env:GITHUB_STEP_SUMMARY
} catch {
    Write-Output '::warning::Could not read sccache statistics.'
    exit 0
}

if (-not $stats.requests_executed) {
    Write-Output '::warning::sccache processed no cacheable compilations. Check the MSBuild wrapper and per-file /Fo settings.'
} elseif ($stats.cache_errors.counts.'C/C++' -or $stats.cache_read_errors -or $stats.cache_write_errors -or $stats.cache_timeouts) {
    Write-Output '::warning::sccache reported cache errors or timeouts. See the job summary.'
}
