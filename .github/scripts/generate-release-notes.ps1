$ErrorActionPreference = "Stop"

function Set-Output {
    param([string]$Name, [string]$Value)
    $delimiter = "MUTEAD_OUTPUT_" + [Guid]::NewGuid().ToString("N")
    Add-Content -Path $env:GITHUB_OUTPUT -Value "$Name<<$delimiter" -Encoding utf8
    Add-Content -Path $env:GITHUB_OUTPUT -Value $Value -Encoding utf8
    Add-Content -Path $env:GITHUB_OUTPUT -Value $delimiter -Encoding utf8
}

function Limit-Text {
    param([string]$Text, [int]$MaxChars)
    if ([string]::IsNullOrEmpty($Text)) { return "" }
    if ($Text.Length -le $MaxChars) { return $Text }
    return $Text.Substring(0, $MaxChars)
}

$tag = $env:RELEASE_TAG
if ([string]::IsNullOrWhiteSpace($tag)) { throw "RELEASE_TAG is not set" }
$prevTag = $env:PREV_TAG
if ([string]::IsNullOrWhiteSpace($prevTag)) { $prevTag = "" }
$ciUrl = $env:CI_RUN_URL
if ([string]::IsNullOrWhiteSpace($ciUrl)) { throw "CI_RUN_URL is not set" }
$setupHash = $env:SETUP_SHA256
if ([string]::IsNullOrWhiteSpace($setupHash)) { throw "SETUP_SHA256 is not set" }
$zipHash = $env:ZIP_SHA256
if ([string]::IsNullOrWhiteSpace($zipHash)) { throw "ZIP_SHA256 is not set" }
$commitsFile = $env:COMMITS_FILE
if ([string]::IsNullOrWhiteSpace($commitsFile) -or -not (Test-Path -LiteralPath $commitsFile -PathType Leaf)) {
    throw "COMMITS_FILE is missing: $commitsFile"
}
$commitLines = @(Get-Content -LiteralPath $commitsFile -Encoding UTF8 | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
if ($commitLines.Count -eq 0) { $commitLines = @("No commit list available.") }
$commitsText = (($commitLines | ForEach-Object { "- $_" }) -join "`n")
$prevDisplay = if ([string]::IsNullOrWhiteSpace($prevTag)) { "(none / no previous v* tag)" } else { $prevTag }

$fallbackTemplate = @'
## 🇰🇷 한국어

안녕하세요, 빛가람입니다! ✨

MuteAd **__TAG__** 업데이트가 준비되었어요. 바쁘신 와중에 찾아주셔서 정말 감사해요!

> **업데이트 방법:** OBS를 완전히 종료한 뒤 `MuteAd-windows-x64-setup.exe`를 실행해 주세요. 필터와 설정은 그대로 안전하게 유지돼요.

### ✨ 새로 추가된 기능 / What's New

이번 릴리스에 포함된 변경 사항이에요:

__COMMITS__

### 🎨 화면 다듬기 / UI & Experience Improvements

UI와 사용 경험을 다듬는 변경 사항은 위 커밋 목록에서 확인할 수 있어요.

### 🐛 고쳐진 불편한 점 / Bug Fixes

이번 릴리스에 포함된 수정 사항도 위 커밋 목록을 참고해 주세요.

### 📦 다운로드 안내 / Download guide

- **MuteAd-windows-x64-setup.exe (권장):** 설치 프로그램을 실행하면 OBS 플러그인을 쉽게 설치·업데이트할 수 있어요.
- **MuteAd-windows-x64.zip (수동 설치):** `obs-studio/plugins/mutead/` 폴더를 OBS 플러그인 경로에 직접 복사해요.
- **Uninstall-MuteAd.bat (선택):** 플러그인을 깔끔하게 제거하고 싶을 때 함께 사용할 수 있어요.

> ⚠️ **브라우저 & Windows SmartScreen 안내:** 브라우저에서 다운로드가 끝나면 `Ctrl + J`를 눌러 다운로드 목록에서 파일을 열어 주세요. Windows SmartScreen이 파일을 보호했다며 경고를 띄우면 `추가 정보 → 실행`을 눌러 계속 진행할 수 있어요.

### 🔐 보안 확인 / Security scan

스캔 결과는 아직 여기서 확인할 수 없으니, 받으신 파일의 SHA-256 해시로 직접 확인해 보세요.

- Setup · VirusTotal: https://www.virustotal.com/gui/file/__SETUP_HASH__
- Setup · Hybrid Analysis: https://hybrid-analysis.com/sample/__SETUP_HASH__
- ZIP · VirusTotal: https://www.virustotal.com/gui/file/__ZIP_HASH__

<details>
<summary>CI 실행 및 SHA-256 체크섬 / CI run &amp; SHA-256 checksums</summary>

- CI run: __CI_URL__
- `MuteAd-windows-x64-setup.exe`: `__SETUP_HASH__`
- `MuteAd-windows-x64.zip`: `__ZIP_HASH__`
- Tag: `__TAG__` (previous tag: `__PREV_TAG__`)

</details>

### 🛠️ 유지보수 & SemVer

- 방송이 먼저라서 답변이나 업데이트가 늦어질 수 있어요.
- 안정성과 유지보수에 집중하고 있으며, 정말 유용한 기능 아이디어는 Issues에서 언제든 환영해요.
- 정기·주요 의존성 업데이트는 매달 `Dependabot`과 자동 테스트·수정 워크플로(AI 보조)가 점검·복구하고, 새 기능과 최종 릴리스 확인은 직접 검토해요.

| 구분 | 의미 |
| --- | --- |
| MAJOR | 큰 변화 (호환성에 영향이 갈 수 있어요) |
| MINOR | 새 기능과 개선 |
| PATCH | 버그·안정성 수정 |

버전은 `MAJOR.MINOR.PATCH` 순서로 비교해요. 숫자로 비교하면 `v1.2.10`이 `v1.2.2`보다 최신이며, Releases 페이지에서 `Latest`로 표시된 버전을 받으면 돼요.

## 🇺🇸 English

Hi everyone — Bitgaram here! ✨

MuteAd **__TAG__** is ready. Thank you so much for stopping by and supporting the project!

> **How to update:** Close OBS completely and run `MuteAd-windows-x64-setup.exe`. Your filters and settings stay safe and intact.

### ✨ What's New

Changes included in this release:

__COMMITS_EN__

### 🎨 UI & Experience Improvements

See the commit list above for the UI and experience refinements included in this release.

### 🐛 Bug Fixes

The fixes included in this release are listed in the commits above.

### 📦 Download Guide

- **MuteAd-windows-x64-setup.exe (recommended):** Run the installer to install or update the OBS plugin easily.
- **MuteAd-windows-x64.zip (manual install):** Copy the `obs-studio/plugins/mutead/` folder directly into your OBS plugins path.
- **Uninstall-MuteAd.bat (optional):** Use this helper when you want to cleanly remove the plugin.

> ⚠️ **Browser & Windows SmartScreen note:** After downloading in your browser, press `Ctrl + J` and open the file from the downloads list. If Windows SmartScreen warns you that it protected your PC, choose `More info → Run anyway` to continue.

### 🔐 Security Scan

Scan results are not claimed here — verify the downloaded files yourself using their SHA-256 hashes.

- Setup · VirusTotal: https://www.virustotal.com/gui/file/__SETUP_HASH__
- Setup · Hybrid Analysis: https://hybrid-analysis.com/sample/__SETUP_HASH__
- ZIP · VirusTotal: https://www.virustotal.com/gui/file/__ZIP_HASH__

<details>
<summary>CI run &amp; SHA-256 checksums</summary>

- CI run: __CI_URL__
- `MuteAd-windows-x64-setup.exe`: `__SETUP_HASH__`
- `MuteAd-windows-x64.zip`: `__ZIP_HASH__`
- Tag: `__TAG__` (previous tag: `__PREV_TAG__`)

</details>

### 🛠️ Maintenance & SemVer

- Streaming comes first, so replies and updates may be infrequent.
- The focus is on stability and upkeep, and genuinely useful feature ideas are always welcome in Issues.
- Routine and major dependency updates are checked and repaired monthly by `Dependabot` plus automated test/fix workflows (AI-assisted), while new features and final release checks are reviewed directly.

| Part | Meaning |
| --- | --- |
| MAJOR | Big changes (may affect compatibility) |
| MINOR | New features and improvements |
| PATCH | Bug and stability fixes |

Versions are compared as `MAJOR.MINOR.PATCH`. Numerically, `v1.2.10` is newer than `v1.2.2`, and `Latest` on the Releases page is always the one to grab.
'@

function New-FallbackBody {
    $body = $fallbackTemplate
    $body = $body.Replace("__TAG__", $tag)
    $body = $body.Replace("__PREV_TAG__", $prevDisplay)
    $body = $body.Replace("__COMMITS__", $commitsText)
    $body = $body.Replace("__COMMITS_EN__", $commitsText)
    $body = $body.Replace("__SETUP_HASH__", $setupHash)
    $body = $body.Replace("__ZIP_HASH__", $zipHash)
    $body = $body.Replace("__CI_URL__", $ciUrl)
    return $body
}

$title = "MuteAd $tag — Release"
$body = New-FallbackBody
$usedAi = $false

if (-not [string]::IsNullOrWhiteSpace($env:VAAYA_API_KEY)) {
    try {
        $systemPrompt = @'
You write warm, friendly, accurate bilingual GitHub release notes for MuteAd (OBS Studio browser-source plugin by Bitgaram).
Return ONLY strict JSON with exact schema {"title":"...","body":"..."} — no markdown fences, no extra commentary.
Title rules:
- Emoji-free English title in exact format: MuteAd <tag> — <Short 3-6 word highlight>
- Use the provided tag verbatim (for example: MuteAd v1.2.0 — Faster, Calmer Updates).
Body rules:
- Markdown, starting with "## 🇰🇷 한국어" section, followed by "## 🇺🇸 English" section.
- Matching Bitgaram's warm house style with greetings "안녕하세요, 빛가람입니다! ✨" and "Hi everyone — Bitgaram here! ✨".
- Include a simple update tip: close OBS completely and run MuteAd-windows-x64-setup.exe; filters & settings stay safe.
- Include clear sections in both languages: "### ✨ 새로 추가된 기능 / What's New", "### 🎨 화면 다듬기 / UI & Experience Improvements", "### 🐛 고쳐진 불편한 점 / Bug Fixes". Only describe changes supported by the provided commit list; never invent features or fixes.
- Include a plain download guide (MuteAd-windows-x64-setup.exe recommended, MuteAd-windows-x64.zip manual install, Uninstall-MuteAd.bat optional).
- Include a friendly browser & Windows SmartScreen caution box: press Ctrl + J to keep/download, and on SmartScreen choose 추가 정보 → 실행 / More info → Run anyway.
- Include a security scan section with these EXACT direct links and hashes (do not claim scan results or "clean" verdicts):
  * https://www.virustotal.com/gui/file/<setup_sha256>
  * https://hybrid-analysis.com/sample/<setup_sha256>
  * https://www.virustotal.com/gui/file/<zip_sha256>
- Include a collapsible <details> block with the public CI run URL and both exact SHA-256 checksums.
- Include a concise maintenance & SemVer footer in both languages: streaming comes first so replies/updates may be infrequent; focus on stability & upkeep while welcoming genuinely useful feature ideas in Issues; routine & major dependency updates checked/repaired monthly by Dependabot and automated test/fix workflows (AI-assisted) while new features and final release checks are reviewed directly; a brief MAJOR / MINOR / PATCH table noting v1.2.10 is newer than v1.2.2 and Latest is always the one to grab.
- Never invent scan results, features, or bug fixes. Use natural native English (YouTube/Twitch context where helpful).
'@
        $userPrompt = @'
Generate the release JSON for these exact inputs:
TAG: __TAG__
PREVIOUS_TAG: __PREV_TAG__
CI_RUN_URL: __CI_URL__
SETUP_SHA256: __SETUP_HASH__
ZIP_SHA256: __ZIP_HASH__
COMMITS:
__COMMITS__
'@
        $userPrompt = $userPrompt.Replace("__TAG__", $tag)
        $userPrompt = $userPrompt.Replace("__PREV_TAG__", $prevDisplay)
        $userPrompt = $userPrompt.Replace("__CI_URL__", $ciUrl)
        $userPrompt = $userPrompt.Replace("__SETUP_HASH__", $setupHash)
        $userPrompt = $userPrompt.Replace("__ZIP_HASH__", $zipHash)
        $userPrompt = $userPrompt.Replace("__COMMITS__", $commitsText)

        $payloadObject = @{
            model = "deepseek/deepseek-v4.1-flash:free"
            temperature = 0
            messages = @(
                @{ role = "system"; content = $systemPrompt },
                @{ role = "user"; content = $userPrompt }
            )
        }
        $payload = $payloadObject | ConvertTo-Json -Depth 8 -Compress
        $requestPath = Join-Path $env:RUNNER_TEMP "vaaya-release-request.json"
        $responsePath = Join-Path $env:RUNNER_TEMP "vaaya-release-response.json"
        [IO.File]::WriteAllText($requestPath, $payload, [Text.UTF8Encoding]::new($false))
        if (Test-Path -LiteralPath $responsePath) { Remove-Item -LiteralPath $responsePath -Force }
        $statusText = & curl.exe --max-time 90 --silent --show-error --output $responsePath --write-out "%{http_code}" `
            --header "Content-Type: application/json" `
            --header "Authorization: Bearer $env:VAAYA_API_KEY" `
            --request POST --data-binary "@$requestPath" `
            "https://vaaya.ai/api/llm/v1/chat/completions" 2>&1 | Out-String
        if ($LASTEXITCODE -ne 0) { throw "Vaaya request failed or timed out (curl exit $LASTEXITCODE)" }
        $status = 0
        if (-not [int]::TryParse($statusText.Trim(), [ref]$status) -or $status -lt 200 -or $status -ge 300) {
            throw "Vaaya returned HTTP status $($statusText.Trim())"
        }
        $responseText = [IO.File]::ReadAllText($responsePath)
        $response = $responseText | ConvertFrom-Json -Depth 12 -ErrorAction Stop
        $content = [string]$response.choices[0].message.content
        if ([string]::IsNullOrWhiteSpace($content)) { throw "Vaaya response content was empty" }
        $content = $content.Trim()
        if ($content.StartsWith('```')) {
            $content = $content -replace '^```(?:json)?\s*', ''
            $content = $content -replace '\s*```$', ''
            $content = $content.Trim()
        }
        $parsed = $content | ConvertFrom-Json -Depth 12 -ErrorAction Stop
        if (-not ($parsed.PSObject.Properties["title"]) -or -not ($parsed.PSObject.Properties["body"])) {
            throw "Vaaya release JSON is missing title or body"
        }
        $candidateTitle = [string]$parsed.title
        $candidateBody = [string]$parsed.body
        if ([string]::IsNullOrWhiteSpace($candidateTitle) -or [string]::IsNullOrWhiteSpace($candidateBody)) {
            throw "Vaaya release title or body is empty"
        }
        $candidateTitle = ($candidateTitle -replace '[\r\n]+', ' ').Trim()
        $expectedPrefix = "MuteAd $tag — "
        if (-not $candidateTitle.StartsWith($expectedPrefix, [StringComparison]::Ordinal)) {
            throw "Vaaya release title does not start with '$expectedPrefix'"
        }
        if ($candidateTitle.Length -gt 120 -or $candidateTitle -notmatch '^[ -~\u2014]+$') {
            throw "Vaaya release title is too long or contains emoji/unsupported characters"
        }
        $requiredSnippets = @(
            "## 🇰🇷 한국어",
            "## 🇺🇸 English",
            $setupHash,
            $zipHash,
            $ciUrl,
            "https://www.virustotal.com/gui/file/$setupHash",
            "https://hybrid-analysis.com/sample/$setupHash",
            "https://www.virustotal.com/gui/file/$zipHash",
            "SmartScreen",
            "Dependabot",
            "MuteAd-windows-x64-setup.exe",
            "MuteAd-windows-x64.zip",
            "Uninstall-MuteAd.bat"
        )
        foreach ($snippet in $requiredSnippets) {
            if (-not $candidateBody.Contains($snippet)) {
                throw "Vaaya release body is missing required content: $snippet"
            }
        }
        if ($candidateBody -notmatch '(?i)\b(semver|major\.minor\.patch|versioning)\b') {
            throw "Vaaya release body is missing versioning guidance (SemVer / MAJOR.MINOR.PATCH / versioning)"
        }
        $title = $candidateTitle
        $body = $candidateBody
        $usedAi = $true
        Write-Host "Release notes generated with Vaaya."
    } catch {
        Write-Host "Vaaya release notes unavailable; using bilingual fallback template: $($_.Exception.Message)"
        $title = "MuteAd $tag — Release"
        $body = New-FallbackBody
        $usedAi = $false
    }
} else {
    Write-Host "VAAYA_API_KEY is not set; using bilingual fallback template."
}

if (-not $usedAi) {
    $title = "MuteAd $tag — Release"
    $body = New-FallbackBody
}

$notesPath = Join-Path $env:RUNNER_TEMP "release-notes.md"
[IO.File]::WriteAllText($notesPath, $body.TrimEnd() + "`n", [Text.UTF8Encoding]::new($false))
Set-Output "title" $title
Set-Output "body_path" ($notesPath -replace '\\', '/')
Write-Host "Release title: $title"
Write-Host "Release notes written to $notesPath ($(($body.Length)) chars)"
