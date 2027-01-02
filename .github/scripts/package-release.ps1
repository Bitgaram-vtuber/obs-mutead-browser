$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.IO.Compression.FileSystem

function Set-Output {
    param([string]$Name, [string]$Value)
    Add-Content -Path $env:GITHUB_OUTPUT -Value "$Name=$Value" -Encoding utf8
}

$tempRoot = $env:RUNNER_TEMP
if ([string]::IsNullOrWhiteSpace($tempRoot)) { throw "RUNNER_TEMP is not set" }

$setupDir = Join-Path $tempRoot "release-assets\setup"
$packageDir = Join-Path $tempRoot "release-assets\package"
$releaseDir = Join-Path $tempRoot "release"
$zipStage = Join-Path $tempRoot "release-zip-stage"

if (Test-Path -LiteralPath $releaseDir) { Remove-Item -LiteralPath $releaseDir -Recurse -Force }
if (Test-Path -LiteralPath $zipStage) { Remove-Item -LiteralPath $zipStage -Recurse -Force }
New-Item -ItemType Directory -Force -Path $releaseDir | Out-Null

$setupFile = Get-ChildItem -LiteralPath $setupDir -Recurse -File -Filter "MuteAd-windows-x64-setup.exe" | Select-Object -First 1
if (-not $setupFile) {
    throw "MuteAd-windows-x64-setup.exe was not found under $setupDir"
}
$setupPath = Join-Path $releaseDir "MuteAd-windows-x64-setup.exe"
Copy-Item -LiteralPath $setupFile.FullName -Destination $setupPath -Force

$muteadDir = Join-Path $packageDir "obs-studio\plugins\mutead"
if (-not (Test-Path -LiteralPath (Join-Path $muteadDir "mutead.dll") -PathType Leaf)) {
    $found = Get-ChildItem -LiteralPath $packageDir -Recurse -Directory -Filter "mutead" -ErrorAction SilentlyContinue |
        Where-Object {
            $_.Parent.Name -eq "plugins" -and $_.Parent.Parent.Name -eq "obs-studio"
        } | Select-Object -First 1
    if ($found) { $muteadDir = $found.FullName }
}
if (-not (Test-Path -LiteralPath (Join-Path $muteadDir "mutead.dll") -PathType Leaf)) {
    throw "Expected package layout obs-studio/plugins/mutead/mutead.dll was not found under $packageDir"
}

$stagedMutead = Join-Path $zipStage "obs-studio\plugins\mutead"
New-Item -ItemType Directory -Force -Path $stagedMutead | Out-Null
Copy-Item -Path (Join-Path $muteadDir "*") -Destination $stagedMutead -Recurse -Force

$zipPath = Join-Path $releaseDir "MuteAd-windows-x64.zip"
[System.IO.Compression.ZipFile]::CreateFromDirectory(
    $zipStage,
    $zipPath,
    [System.IO.Compression.CompressionLevel]::Optimal,
    $false
)

$archive = [System.IO.Compression.ZipFile]::OpenRead($zipPath)
try {
    $entries = @($archive.Entries | ForEach-Object { $_.FullName -replace '\\', '/' })
    if ($entries.Count -eq 0) { throw "Generated zip is empty" }
    $unexpected = @($entries | Where-Object { -not $_.StartsWith("obs-studio/plugins/mutead/") })
    if ($unexpected.Count -gt 0) {
        throw "Unexpected zip layout; first unexpected entry: $($unexpected[0])"
    }
    if (-not ($entries -contains "obs-studio/plugins/mutead/mutead.dll")) {
        throw "Generated zip is missing obs-studio/plugins/mutead/mutead.dll"
    }
} finally {
    $archive.Dispose()
}

$uninstallSource = Join-Path $env:GITHUB_WORKSPACE "installer\Uninstall-MuteAd.bat"
if (-not (Test-Path -LiteralPath $uninstallSource -PathType Leaf)) {
    throw "installer/Uninstall-MuteAd.bat was not found at $uninstallSource"
}
$uninstallPath = Join-Path $releaseDir "Uninstall-MuteAd.bat"
Copy-Item -LiteralPath $uninstallSource -Destination $uninstallPath -Force

$setupHash = (Get-FileHash -LiteralPath $setupPath -Algorithm SHA256).Hash.ToLowerInvariant()
$zipHash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()

$currentTag = $env:GITHUB_REF_NAME
if ([string]::IsNullOrWhiteSpace($currentTag)) { throw "GITHUB_REF_NAME is not set" }
$tags = @(& git for-each-ref --sort=-version:refname "--format=%(refname:short)" "refs/tags/v*" |
    ForEach-Object { $_.Trim() } |
    Where-Object { -not [string]::IsNullOrWhiteSpace($_) -and $_ -ne $currentTag })
$prevTag = ""
if ($tags.Count -gt 0) { $prevTag = [string]$tags[0] }

$commitLines = @()
if (-not [string]::IsNullOrWhiteSpace($prevTag)) {
    $commitLines = @(& git log "$prevTag..$currentTag" --oneline | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
} else {
    $commitLines = @(& git log -20 --oneline | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
}
if ($commitLines.Count -eq 0) {
    $commitLines = @("No commit list available (shallow history or empty range).")
}
$commitsPath = Join-Path $tempRoot "release-commits.txt"
[System.IO.File]::WriteAllLines($commitsPath, [string[]]$commitLines, [Text.UTF8Encoding]::new($false))

Write-Host "Release files prepared in $releaseDir"
Write-Host "Previous tag: $prevTag"
Write-Host "Setup SHA-256: $setupHash"
Write-Host "Zip SHA-256: $zipHash"

Set-Output "release_dir" ($releaseDir -replace '\\', '/')
Set-Output "setup_path" ($setupPath -replace '\\', '/')
Set-Output "zip_path" ($zipPath -replace '\\', '/')
Set-Output "uninstall_path" ($uninstallPath -replace '\\', '/')
Set-Output "setup_sha256" $setupHash
Set-Output "zip_sha256" $zipHash
Set-Output "prev_tag" $prevTag
Set-Output "commits_path" ($commitsPath -replace '\\', '/')
