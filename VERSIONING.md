# 🏷️ MuteAd 버전 규칙 / Versioning

MuteAd는 `vMAJOR.MINOR.PATCH` 3자리 SemVer를 써요. 이 문서는 버전을 올리는 기준과, 어떤 커밋이 자동으로 릴리스되는지를 정리한 거예요.

## 🇰🇷 한국어

### 형식: `vMAJOR.MINOR.PATCH`

- 점(`.`)으로 나뉜 **독립된 정수 세 개**예요. 소수(decimal)가 아니에요.
- `v1.2.9 -> v1.2.10 -> v1.2.11` 순서로 올라가요. `v1.2.10`은 `v1.2.2`보다 최신이에요.
- `v1.2.0.1` 같은 4단계 버전은 쓰지 않아요.
- 버전은 숫자 크기로 비교해요(`git for-each-ref --sort=-version:refname`).

| 자리 | 의미 | 올리는 때 |
| --- | --- | --- |
| `MAJOR` | 큰 변화 | 호환성을 깰 수 있는 변경 (`feat!:` / breaking change) |
| `MINOR` | 새 기능 | 뒤로 호환되는 새 기능 (`feat:`) |
| `PATCH` | 수정 | 버그·안정성 수정 (`fix:`), Rust 의존성 업데이트 (`chore(deps):`) |

### 올림 규칙

- `PATCH`는 1씩 올려요: `v1.2.9 -> v1.2.10 -> v1.2.11`. 패치에서 `v1.3.0`으로 건너뛰지 않아요.
- `MINOR`가 올라가면 `PATCH`는 `0`으로 돌아가요: `v1.2.10 -> v1.3.0` (새 기능)
- `MAJOR`가 올라가면 `MINOR`와 `PATCH`는 `0`으로 돌아가요: `v1.x.x -> v2.0.0` (호환성 깨는 변경)

### 어떤 커밋이 릴리스되나요?

| 커밋 | 예 | 버전 | 릴리스 |
| --- | --- | --- | --- |
| `chore(deps):` | Rust 의존성 업데이트 (`adblock-rust` 등) | 자동 `PATCH +1` | 자동: 빌드 → Vaaya 이중 언어 노트 → `Latest`로 정식 게시 (`draft: false`) |
| `chore(ci):` | GitHub Actions 워크플로 업데이트 | 없음 | 없음 |
| `docs:` 등 | 문서·잡일 변경 | 없음 | 없음 |
| `fix:` | 버그 수정 | 수동 태그 푸시 `PATCH +1` | 태그 푸시 후 자동: 빌드 → 노트 → 정식 게시 (`draft: false`) |
| `feat:` | 새 기능 | 수동 태그 푸시 `MINOR +1` | 태그 푸시 후 자동: 빌드 → 노트 → 정식 게시 (`draft: false`) |
| `feat!:` | 호환성을 깨는 변경 | 수동 태그 푸시 `MAJOR +1` | 태그 푸시 후 자동: 빌드 → 노트 → 정식 게시 (`draft: false`) |

> 💡 `chore(deps):` 커밋이 `main`에 머지되면 `Build Windows`가 통과한 뒤 자동으로 다음 `PATCH` 태그를 만들고 릴리스해요. `chore(ci):`는 플러그인 바이너리가 바뀌지 않아서 버전을 올리지 않아요.

## 🇺🇸 English

### Format: `vMAJOR.MINOR.PATCH`

- Three **independent integers** separated by dots — not decimals.
- Versions go `v1.2.9 -> v1.2.10 -> v1.2.11`. `v1.2.10` is newer than `v1.2.2`.
- Four-part versions such as `v1.2.0.1` are never used.
- Versions are compared numerically (like `git for-each-ref --sort=-version:refname`).

| Part | Meaning | Bumped when |
| --- | --- | --- |
| `MAJOR` | Big changes | Compatibility-breaking changes (`feat!:` / breaking change) |
| `MINOR` | New features | Backward-compatible new features (`feat:`) |
| `PATCH` | Fixes | Bug and stability fixes (`fix:`), Rust dependency updates (`chore(deps):`) |

### Bump rules

- `PATCH` goes up by one: `v1.2.9 -> v1.2.10 -> v1.2.11`. A patch never jumps to `v1.3.0`.
- When `MINOR` goes up, `PATCH` resets to `0`: `v1.2.10 -> v1.3.0` (new features)
- When `MAJOR` goes up, `MINOR` and `PATCH` reset to `0`: `v1.x.x -> v2.0.0` (breaking changes)

### Which commits make a release?

| Commit | Example | Version | Release |
| --- | --- | --- | --- |
| `chore(deps):` | Rust dependency updates (such as `adblock-rust`) | Automatic `PATCH +1` | Automatic: build → Vaaya bilingual notes → published as `Latest` (`draft: false`) |
| `chore(ci):` | GitHub Actions workflow bumps | None | None |
| `docs:` etc. | Documentation and chores | None | None |
| `fix:` | Bug fix | Manual tag push `PATCH +1` | After the tag push, automatic: build → notes → publish (`draft: false`) |
| `feat:` | New feature | Manual tag push `MINOR +1` | After the tag push, automatic: build → notes → publish (`draft: false`) |
| `feat!:` | Breaking change | Manual tag push `MAJOR +1` | After the tag push, automatic: build → notes → publish (`draft: false`) |

> 💡 When a `chore(deps):` commit lands on `main`, `Build Windows` must pass and then the next `PATCH` tag is created and released automatically. `chore(ci):` commits do not change the plugin binary, so they never bump the version.
