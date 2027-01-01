param(
    [string]$LogPath = $env:CHECK_LOG
)

$ErrorActionPreference = "Stop"
$repoRoot = (Get-Location).Path
$cratesPrefix = [IO.Path]::GetFullPath((Join-Path $repoRoot "crates")) + [IO.Path]::DirectorySeparatorChar
$touched = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)

function Post-PRComment {
    param([string]$Body)
    try {
        & gh pr comment $env:PR_URL --body $Body 2>&1 | Out-Null
    } catch {
        Write-Host "Unable to post PR comment: $_"
    }
}

function Limit-Text {
    param([string]$Text, [int]$MaxChars)
    if ([string]::IsNullOrEmpty($Text)) { return "" }
    if ($Text.Length -le $MaxChars) { return $Text }
    return $Text.Substring($Text.Length - $MaxChars)
}

function Try-AutoMerge {
    & gh pr merge --auto --squash $env:PR_URL 2>&1 | Out-Host
    if ($LASTEXITCODE -ne 0) {
        Post-PRComment "Automated checks passed. Auto-merge could not be enabled (it may be disabled in this repository or branch protection is missing), so a maintainer can merge once ready."
    }
}

function Restore-TouchedFiles {
    if ($touched.Count -eq 0) { return }
    $paths = @($touched)
    & git checkout -- @paths 2>&1 | Out-Host
    $touched.Clear()
}

function Read-CheckLog {
    if (Test-Path -LiteralPath $LogPath -PathType Leaf) {
        return [IO.File]::ReadAllText($LogPath)
    }
    return "Verification log was not found at $LogPath"
}

function Get-FailingFiles {
    param([string]$LogText)
    $paths = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $matches = [regex]::Matches($LogText, 'crates[/\\][A-Za-z0-9_./\\-]+\.rs')
    foreach ($match in $matches) {
        $rel = ($match.Value -replace '\\', '/')
        if ($rel -match '\.\.') { continue }
        $full = Join-Path $repoRoot $rel
        if (Test-Path -LiteralPath $full -PathType Leaf) {
            $paths.Add($rel) | Out-Null
        }
    }
    return @($paths | Sort-Object)
}

function Invoke-VaayaRepair {
    param(
        [string]$ErrorText,
        [string[]]$Files
    )

    $systemPrompt = @'
You are repairing a Rust dependency update breakage in the MuteAd OBS plugin.
Return ONLY strict JSON (no markdown fences, no commentary) with this exact schema:
{"files":[{"path":"crates/...relative/path.rs","content":"COMPLETE updated file contents"}]}
Rules:
- Only edit the listed failing Rust source files under crates/.
- Make minimal, production-safe fixes compatible with stable Rust 2021 and Windows.
- Preserve every existing test and assertion. Never delete tests, weaken assertions, add #[ignore], or add blanket allow(...) attributes just to make checks pass.
- Never edit Cargo.toml, Cargo.lock, .github/, installer/, LICENSE*, README*, or any file outside crates/.
- Output valid JSON with properly escaped strings and complete file contents.
'@

    $builder = [System.Text.StringBuilder]::new()
    [void]$builder.AppendLine("Fix the following failing checks. Keep tests and assertions intact.")
    [void]$builder.AppendLine("")
    [void]$builder.AppendLine("Error log (truncated):")
    [void]$builder.AppendLine((Limit-Text $ErrorText 16000))
    [void]$builder.AppendLine("")
    [void]$builder.AppendLine("Failing Rust source files under crates/:")
    foreach ($rel in $Files) {
        $full = Join-Path $repoRoot $rel
        $content = [IO.File]::ReadAllText($full)
        [void]$builder.AppendLine("--- $rel ---")
        [void]$builder.AppendLine($content)
    }

    $payloadObject = @{
        model = "deepseek/deepseek-v4.1-flash:free"
        temperature = 0
        messages = @(
            @{ role = "system"; content = $systemPrompt },
            @{ role = "user"; content = $builder.ToString() }
        )
    }
    $payload = $payloadObject | ConvertTo-Json -Depth 8 -Compress
    $requestPath = Join-Path $env:RUNNER_TEMP "vaaya-repair-request.json"
    $responsePath = Join-Path $env:RUNNER_TEMP "vaaya-repair-response.json"
    [IO.File]::WriteAllText($requestPath, $payload, [Text.UTF8Encoding]::new($false))
    if (Test-Path -LiteralPath $responsePath) { Remove-Item -LiteralPath $responsePath -Force }

    $statusText = & curl.exe --max-time 90 --silent --show-error --output $responsePath --write-out "%{http_code}" `
        --header "Content-Type: application/json" `
        --header "Authorization: Bearer $env:VAAYA_API_KEY" `
        --request POST --data-binary "@$requestPath" `
        "https://vaaya.ai/api/llm/v1/chat/completions" 2>&1 | Out-String
    if ($LASTEXITCODE -ne 0) {
        throw "Vaaya request failed or timed out (curl exit $LASTEXITCODE)"
    }
    $status = 0
    if (-not [int]::TryParse($statusText.Trim(), [ref]$status) -or $status -lt 200 -or $status -ge 300) {
        throw "Vaaya returned HTTP status $($statusText.Trim())"
    }
    if (-not (Test-Path -LiteralPath $responsePath -PathType Leaf)) {
        throw "Vaaya response file was not created"
    }
    $responseText = [IO.File]::ReadAllText($responsePath)
    $response = $responseText | ConvertFrom-Json -Depth 12 -ErrorAction Stop
    $content = [string]$response.choices[0].message.content
    if ([string]::IsNullOrWhiteSpace($content)) {
        throw "Vaaya response content was empty"
    }
    $content = $content.Trim()
    if ($content.StartsWith('```')) {
        $content = $content -replace '^```(?:json)?\s*', ''
        $content = $content -replace '\s*```$', ''
        $content = $content.Trim()
    }
    $parsed = $content | ConvertFrom-Json -Depth 12 -ErrorAction Stop
    if (-not ($parsed.PSObject.Properties["files"])) {
        throw "Vaaya JSON is missing files array"
    }
    $rawFiles = @($parsed.files)
    if ($rawFiles.Count -eq 0 -or $rawFiles.Count -gt 6) {
        throw "Vaaya JSON must contain between 1 and 6 file edits"
    }

    $validated = @()
    foreach ($edit in $rawFiles) {
        if (-not ($edit.PSObject.Properties["path"]) -or -not ($edit.PSObject.Properties["content"])) {
            throw "Vaaya edit is missing path or content"
        }
        $rawPath = [string]$edit.path
        $newContent = [string]$edit.content
        if ([string]::IsNullOrWhiteSpace($rawPath) -or [string]::IsNullOrWhiteSpace($newContent)) {
            throw "Vaaya edit path or content is empty"
        }
        $rel = ($rawPath.Trim() -replace '\\', '/')
        if ($rel.StartsWith('/') -or $rel -match '(^|/)\.\.(/|$)' -or $rel -notmatch '^crates/[A-Za-z0-9_./-]+\.rs$') {
            throw "Rejected edit outside crates/ Rust sources: $rel"
        }
        $full = [IO.Path]::GetFullPath((Join-Path $repoRoot $rel))
        if (-not $full.StartsWith($cratesPrefix, [StringComparison]::OrdinalIgnoreCase)) {
            throw "Rejected edit outside crates/: $rel"
        }
        if (-not (Test-Path -LiteralPath $full -PathType Leaf)) {
            throw "Rejected edit for missing file: $rel"
        }
        $oldContent = [IO.File]::ReadAllText($full)
        if ($newContent.Length -gt 524288) {
            throw "Rejected oversized edit for $rel"
        }
        $maxSize = [Math]::Max($oldContent.Length * 4, $oldContent.Length + 8192)
        if ($newContent.Length -gt $maxSize) {
            throw "Rejected excessively large diff for $rel"
        }

        $oldTestCount = ([regex]::Matches($oldContent, '#\[(?:test|tokio::test)(?:\([^\]]*\))?\]')).Count
        $newTestCount = ([regex]::Matches($newContent, '#\[(?:test|tokio::test)(?:\([^\]]*\))?\]')).Count
        if ($newTestCount -lt $oldTestCount) {
            throw "Rejected edit that removes tests in $rel"
        }
        if (($oldContent -match '#\[cfg\(test\)\]') -and -not ($newContent -match '#\[cfg\(test\)\]')) {
            throw "Rejected edit that removes test module in $rel"
        }
        $oldAssertCount = ([regex]::Matches($oldContent, 'assert(?:_eq|_ne|_matches)?!')).Count
        $newAssertCount = ([regex]::Matches($newContent, 'assert(?:_eq|_ne|_matches)?!')).Count
        if ($newAssertCount -lt $oldAssertCount) {
            throw "Rejected edit that weakens or removes assertions in $rel"
        }
        $oldIgnoreCount = ([regex]::Matches($oldContent, '#\[ignore(?:\([^)]*\))?\]')).Count
        $newIgnoreCount = ([regex]::Matches($newContent, '#\[ignore(?:\([^)]*\))?\]')).Count
        if ($newIgnoreCount -gt $oldIgnoreCount) {
            throw "Rejected edit that adds #[ignore] in $rel"
        }
        $oldAllowCount = ([regex]::Matches($oldContent, '#!?\[allow\(')).Count
        $newAllowCount = ([regex]::Matches($newContent, '#!?\[allow\(')).Count
        if ($newAllowCount -gt $oldAllowCount) {
            throw "Rejected edit that adds allow(...) in $rel"
        }
        $oldTodoCount = ([regex]::Matches($oldContent, '(?:unimplemented|todo)!')).Count
        $newTodoCount = ([regex]::Matches($newContent, '(?:unimplemented|todo)!')).Count
        if ($newTodoCount -gt $oldTodoCount) {
            throw "Rejected edit that adds todo!()/unimplemented!() in $rel"
        }

        $validated += @{
            Path = $rel
            FullPath = $full
            Content = $newContent.Replace("`r`n", "`n")
        }
    }
    return @($validated)
}

function Apply-Edits {
    param([object[]]$Edits)
    foreach ($edit in $Edits) {
        if (-not $touched.Contains($edit.Path)) {
            $touched.Add($edit.Path) | Out-Null
        }
        [IO.File]::WriteAllText($edit.FullPath, $edit.Content, [Text.UTF8Encoding]::new($false))
    }
}

try {
    if ([string]::IsNullOrWhiteSpace($env:VAAYA_API_KEY)) {
        Post-PRComment "Automated dependency checks failed (cargo test --workspace --locked and/or the FFI header check). VAAYA_API_KEY is not configured, so automated repair was skipped. Manual review is needed."
        exit 0
    }

    $lastError = "Unknown verification failure"
    $succeeded = $false
    for ($attempt = 1; $attempt -le 2; $attempt++) {
        try {
            $logText = Read-CheckLog
            $failing = Get-FailingFiles -LogText $logText
            if ($failing.Count -eq 0) {
                throw "No failing Rust source files under crates/ were identified in the error log"
            }
            if ($failing.Count -gt 6) {
                $failing = @($failing | Select-Object -First 6)
            }
            $edits = Invoke-VaayaRepair -ErrorText $logText -Files $failing
            Apply-Edits -Edits $edits
            & (Join-Path $PSScriptRoot "verify-rust.ps1") -LogPath $LogPath
            if ($LASTEXITCODE -eq 0) {
                $succeeded = $true
                break
            }
            $lastError = Limit-Text (Read-CheckLog) 1400
        } catch {
            $lastError = "Attempt ${attempt}: $($_.Exception.Message)"
            Write-Host "AI repair attempt $attempt failed: $lastError"
        }
    }

    if (-not $succeeded) {
        Restore-TouchedFiles
        $excerpt = Limit-Text $lastError 1400
        $body = "Automated dependency checks failed and AI repair could not verify a fix after 2 attempts.`n`nLast error:`n" + $excerpt + "`nPlease review and fix this PR manually."
        Post-PRComment $body
        exit 0
    }

    $changedPaths = @($touched)
    & git add -- @changedPaths
    if ($LASTEXITCODE -ne 0) { throw "git add failed" }
    & git -c user.name="github-actions[bot]" -c user.email="41898282+github-actions[bot]@users.noreply.github.com" `
        commit -m "fix(deps): repair breakage from Dependabot update"
    if ($LASTEXITCODE -ne 0) { throw "git commit failed" }
    & git push origin "HEAD:$env:PR_HEAD_REF"
    if ($LASTEXITCODE -ne 0) { throw "git push failed" }
    $changedText = ($changedPaths -join ", ")
    Post-PRComment "Automated repair succeeded after the dependency update. Changed files: $changedText. Verification: cargo test --workspace --locked passed and the FFI header check is in sync."
    Try-AutoMerge
    exit 0
} catch {
    Restore-TouchedFiles
    $message = $_.Exception.Message
    Post-PRComment "Automated dependency repair stopped safely: $message. Manual review is needed."
    exit 0
}
