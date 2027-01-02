$ErrorActionPreference = "Stop"

# Resolves the release tag for a chore(deps) push to main.
# - Normal case: bump the PATCH of the newest SemVer v* tag (v1.2.0 -> v1.2.1, v1.2.9 -> v1.2.10).
# - Rerun case: the newest tag already points at HEAD, so reuse that tag (resume) instead of bumping again.
# Writes the resolved tag to the pipeline. When MUTEAD_RESOLVE_OUTPUT=1, also writes
# previous_tag / next_tag / resume to $env:GITHUB_OUTPUT.

$tagPattern = '^v(\d+)\.(\d+)\.(\d+)$'
$tags = @(& git for-each-ref --sort=-version:refname "--format=%(refname:short)" "refs/tags/v*" |
    ForEach-Object { $_.Trim() } |
    Where-Object { $_ -match $tagPattern })
if ($tags.Count -eq 0) { throw "No SemVer v* tag found; cannot resolve the next release tag." }

$latest = [string]$tags[0]
$m = [regex]::Match($latest, $tagPattern)
if (-not $m.Success) { throw "Unexpected release tag format: $latest" }

$headSha = (& git rev-parse HEAD | Out-String).Trim()
if ([string]::IsNullOrWhiteSpace($headSha)) { throw "git rev-parse HEAD returned nothing" }
$latestSha = (& git rev-list -n 1 $latest | Out-String).Trim()
if ([string]::IsNullOrWhiteSpace($latestSha)) { throw "git rev-list $latest returned nothing" }

$resume = ($latestSha -eq $headSha)
if ($resume) {
    $target = $latest
} else {
    $major = [int]$m.Groups[1].Value
    $minor = [int]$m.Groups[2].Value
    $patch = [int]$m.Groups[3].Value
    $target = "v{0}.{1}.{2}" -f $major, $minor, ($patch + 1)
    $existing = @(& git tag --list $target)
    if ($existing.Count -gt 0) { throw "Computed next tag $target already exists; refusing to reuse it." }
}

$resumeText = if ($resume) { "true" } else { "false" }
Write-Host "Latest SemVer tag: $latest ($latestSha)"
Write-Host "Release tag for this commit: $target (resume=$resumeText)"
if ($env:MUTEAD_RESOLVE_OUTPUT -eq '1') {
    if ([string]::IsNullOrWhiteSpace($env:GITHUB_OUTPUT)) { throw "GITHUB_OUTPUT is not set" }
    Add-Content -Path $env:GITHUB_OUTPUT -Value "previous_tag=$latest" -Encoding utf8
    Add-Content -Path $env:GITHUB_OUTPUT -Value "next_tag=$target" -Encoding utf8
    Add-Content -Path $env:GITHUB_OUTPUT -Value "resume=$resumeText" -Encoding utf8
}
Write-Output $target
