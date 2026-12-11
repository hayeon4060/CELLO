# CELLO

Digital twin for automotive production-plan simulation. Unreal Engine 5.8.4, C++.

## 처음 합류할 때

### 1. 설치
- Unreal Engine **5.8.4** (Epic Games 런처)
- Visual Studio **2026** Community, 최신 버전 (아래 체크 항목 참고)
- Git for Windows (최신, Git LFS 포함)
- GitHub Desktop
- Azure DevOps 초대 메일의 Gmail 주소로 Microsoft 계정 생성 → 초대 수락

#### Visual Studio 2026 설치 항목
UE 5.8은 **MSVC 14.50.35723 이상**이 필요합니다. VS 2026 18.0~18.2에 들어 있는 그보다 낮은 버전은 엔진이 사용을 막으므로, 설치 후 **최신 버전으로 업데이트**하세요.

**가장 쉬운 방법**: Visual Studio Installer → **추가 → 구성 가져오기** → 저장소의 `.vsconfig` 선택. 아래 항목이 자동으로 체크됩니다.

직접 고를 경우, **워크로드 탭**:
| 체크 | 워크로드 |
|---|---|
| ✅ | **C++를 사용한 게임 개발** (Game development with C++) |
| ✅ | **C++를 사용한 데스크톱 개발** (Desktop development with C++) |
| ✅ | **.NET 데스크톱 개발** (.NET desktop development) |

**"C++를 사용한 게임 개발" 선택 후 오른쪽 '설치 세부 정보'에서**:
| 체크 | 항목 |
|---|---|
| ✅ | Unreal Engine용 IDE 지원 (IDE support for Unreal Engine) |
| ✅ | Unreal Engine 디버거 (Unreal Engine debugger) |
| ✅ | MSVC v14.50 – VS 2026 C++ x64/x86 빌드 도구 (최신) |
| ✅ | MSVC v14.50 ATL (x86 및 x64) |
| ✅ | Windows 11 SDK (10.0.22621.0) |
| ✅ | .NET Framework 4.6.2 대상 팩 |
| ⬜ | Unreal Engine 설치 관리자: 런처가 이미 있으면 해제 |

설치 확인: 빌드 로그에 `Using Visual Studio 14.50...`이 나오면 정상입니다.

### 2. GitHub Desktop 설정 (클론 전에)
**File → Options → Advanced → "Use Git Credential Manager" 체크 → Save**
안 하면 푸시/풀 할 때마다 비밀번호를 물어봅니다. 로그인 창이 뜨면 **개인 계정**으로 로그인.

### 3. 클론
GitHub Desktop → **File → Clone repository → URL** 탭
```
https://dev.azure.com/varion1/CELLO/_git/CELLO
```
경로는 짧게 (예: `C:\Projects\CELLO`).

### 4. 셋업
1. `CELLO.uproject` 우클릭 → **Generate Visual Studio project files**
2. `CELLO.uproject` 더블클릭 → 모듈 리빌드 **예**
3. VS에서는 **`CELLO.slnx`**를 엽니다. 솔루션 탐색기 **Games → CELLO** 우클릭 → **시작 프로젝트로 설정** (처음 한 번만)
   - `.sln`과 `.slnx`는 같은 솔루션이고 형식만 다릅니다. `.slnx`는 VS 2026 기본 형식입니다.
   - 두 파일을 동시에 열지 마세요. VS를 닫을 때 진행되는 업데이트가 실패합니다.

### 5. Unreal MCP (AI 연동)
에디터를 켜면 MCP 서버(`http://127.0.0.1:8000/mcp`)가 자동으로 시작됩니다. 에디터가 꺼져 있으면 연결되지 않습니다.
- **Claude Code**: 프로젝트 폴더에서 `claude` 실행 → `unreal-mcp` 서버 사용 승인 (`.mcp.json`)
- **Codex**: 프로젝트 폴더에서 `codex` 실행 → 프로젝트 신뢰(trust) 승인 시 `.codex/config.toml` 적용
- 그 외 도구: 에디터 **Editor Preferences → Model Context Protocol → Generate Client Config**

## 작업 규칙
커밋 메시지, 브랜치, PR, C++ 규칙은 [`AGENTS.md`](AGENTS.md) 참고. AI 도구도 이 파일을 따릅니다.
- PR은 Azure DevOps 웹에서 생성 (GitHub Desktop의 PR 버튼은 동작 안 함)
- 맵/공용 에셋 수정 전 팀 채팅에 공유, 작업 전 항상 Pull
