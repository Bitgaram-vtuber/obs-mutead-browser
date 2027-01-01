param(
    [Parameter(Mandatory = $true)]
    [string]$LogPath
)

$ErrorActionPreference = "Continue"
$logDir = Split-Path -Parent $LogPath
if (-not [string]::IsNullOrWhiteSpace($logDir)) {
    New-Item -ItemType Directory -Force -Path $logDir | Out-Null
}

$lines = [System.Collections.Generic.List[string]]::new()
function Add-Log {
    param([string]$Text)
    $lines.Add($Text) | Out-Null
    Write-Host $Text
}

$testCode = 1
$headerCode = 1

Add-Log "=== cargo test --workspace --locked ==="
$testOutput = & cargo test --workspace --locked 2>&1 | Out-String
$testCode = $LASTEXITCODE
Add-Log $testOutput

try {
    Add-Log "=== Verify generated C header is up to date ==="
    $tmp = Join-Path $env:RUNNER_TEMP "mutead_filter_check.h"
    $genOutput = & cbindgen --config crates/mutead-filter-ffi/cbindgen.toml --crate mutead-filter-ffi --output $tmp 2>&1 | Out-String
    if ($LASTEXITCODE -ne 0) {
        $headerCode = 1
        Add-Log $genOutput
        Add-Log "cbindgen failed with exit code $LASTEXITCODE"
    } else {
        $normalize = { param($p) ([IO.File]::ReadAllText($p) -replace "`r`n", "`n").TrimEnd() }
        $generated = & $normalize $tmp
        $committed = & $normalize "crates/mutead-filter-ffi/include/mutead_filter.h"
        if ($generated -cne $committed) {
            $headerCode = 1
            Add-Log "Generated header differs from crates/mutead-filter-ffi/include/mutead_filter.h"
            Add-Log (Compare-Object ($committed -split "`n") ($generated -split "`n") | Out-String)
            Add-Log "crates/mutead-filter-ffi/include/mutead_filter.h is out of date. Regenerate it with cbindgen."
        } else {
            $headerCode = 0
            Add-Log "FFI header is in sync."
        }
    }
} catch {
    $headerCode = 1
    Add-Log "FFI header check failed: $_"
}

Add-Log "=== RESULT: test=$testCode header=$headerCode ==="
[System.IO.File]::WriteAllLines($LogPath, $lines, [System.Text.UTF8Encoding]::new($false))

if ($testCode -ne 0 -or $headerCode -ne 0) {
    exit 1
}
exit 0
