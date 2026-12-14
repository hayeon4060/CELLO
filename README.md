# CELLO

Digital twin for automotive production-plan simulation. Unreal Engine 5.8.4, C++.

---

## 처음 합류할 때 (셋업)

이 문서 순서대로 따라 하면 개발을 시작할 수 있습니다.

> 💡 엔진과 Visual Studio는 다운로드가 오래 걸립니다. **2단계 설치를 먼저 걸어 두고** 나머지를 진행하세요.

| 단계 | 할 일 |
|---|---|
| 1 | Azure DevOps 계정 |
| 2 | 프로그램 설치 |
| 3 | 저장소 클론 |
| 4 | Visual Studio 2026 구성 |
| 5 | 프로젝트 열기 |
| 6 | AI 연동 (Unreal MCP) |
| 7 | 작업 기록 훅 설치 |

### 1. Azure DevOps 계정

1. 받은 **Azure DevOps 초대 메일**을 엽니다.
2. 초대받은 Gmail 주소로 **Microsoft 계정을 만들고** 초대를 수락합니다.
3. 확인: 아래 주소가 열리면 됩니다.
   https://dev.azure.com/varion1/CELLO

### 2. 프로그램 설치

| 프로그램 | 다운로드 | 설치 방법 |
|---|---|---|
| **Unreal Engine 5.8.4** (Epic Games 런처) | https://www.unrealengine.com/download | 런처 → **Unreal Engine → 라이브러리** → 엔진 버전 옆 **+** → **5.8.4** 선택 → 설치 |
| **Git for Windows** | https://git-scm.com/download/win | 설치 옵션은 전부 기본값 (Git LFS 포함) |
| **Visual Studio 2026 Community** | https://visualstudio.microsoft.com/downloads/ | 설치 프로그램만 받아 두세요. 설정은 4단계에서 합니다 |
| GitHub Desktop (선택사항) | https://desktop.github.com/download/ | Git GUI. 명령줄이 익숙하면 필요 없습니다. Fork, Sourcetree 등 다른 GUI도 됩니다 |
| Claude Code (선택사항) | https://code.claude.com/docs/en/setup | AI 도구. 쓰는 것만 설치 |
| Codex (선택사항) | https://developers.openai.com/codex | AI 도구. 쓰는 것만 설치 |

### 3. 저장소 클론

저장소 주소:
```
https://dev.azure.com/varion1/CELLO/_git/CELLO
```

> ⚠️ **클론 위치는 `C:\Projects\CELLO`처럼 OneDrive 밖으로** 하세요.
> - `문서`, `바탕화면` 같은 OneDrive 동기화 폴더에 두면 수 GB짜리 빌드 파일을 동기화하느라 빌드가 실패합니다. GitHub Desktop의 기본 위치(`문서\GitHub`)도 여기에 해당할 수 있습니다.
> - 경로가 너무 길면 빌드 중 Windows 경로 길이 제한(260자)에 걸릴 수 있습니다.

**방법 A. 명령줄**
1. 시작 메뉴에서 **PowerShell**을 엽니다. 어느 폴더에서 열려도 상관없습니다.
2. 아래 두 줄을 붙여 넣고(Ctrl+V) Enter를 누릅니다.
   ```
   git lfs install
   git clone https://dev.azure.com/varion1/CELLO/_git/CELLO C:\Projects\CELLO
   ```
   - 첫 줄: Git LFS(큰 에셋 파일용) 설정. PC당 한 번이면 됩니다.
   - 둘째 줄: `C:\Projects\CELLO` 폴더를 만들어 받습니다. 폴더는 자동으로 생깁니다.
3. 로그인 창이 뜨면 1단계의 **Microsoft 계정**으로 로그인합니다.

**방법 B. GitHub Desktop (선택사항)**
1. **File → Options → Advanced → "Use Git Credential Manager" 체크 → Save**
   이걸 안 하면 푸시/풀 할 때마다 비밀번호를 물어봅니다.
2. **File → Clone repository → URL** 탭 → 위 저장소 주소 입력 → Local path를 `C:\Projects\CELLO`로 지정 → Clone
3. 로그인 창이 뜨면 1단계의 **Microsoft 계정**으로 로그인합니다.

### 4. Visual Studio 2026 구성

필요한 항목은 저장소의 `.vsconfig` 파일에 들어 있어서, 불러오기만 하면 자동으로 체크됩니다.

1. 2단계에서 받은 VS 2026 설치 프로그램을 실행합니다. 워크로드 선택 화면이 뜨면 **아무것도 고르지 말고 닫습니다.** Visual Studio Installer 창이 남습니다.
2. **Visual Studio Community 2026** 카드 오른쪽 **자세히 ▾ → 구성 가져오기**
3. 경로 칸에 기본으로 적힌 `문서\.vsconfig` 대신 **클론한 폴더의 `.vsconfig`**를 선택합니다. (예: `C:\Projects\CELLO\.vsconfig`)
4. 다음 화면에서 **수정** 또는 **설치**를 누릅니다.

> 이미 VS 2026이 설치돼 있다면 카드의 **업데이트**를 먼저 한 뒤 2번부터 하세요.
> 구성 가져오기를 빠뜨려도 5단계에서 `CELLO.slnx`를 열면 VS가 빠진 항목 설치를 제안합니다. 그때 **설치**를 누르면 됩니다.

**참고: 직접 체크할 경우** (구성 가져오기를 했다면 건너뛰세요)

워크로드 탭:
| 체크 | 워크로드 |
|---|---|
| ✅ | **C++를 사용한 게임 개발** (Game development with C++) |
| ✅ | **C++를 사용한 데스크톱 개발** (Desktop development with C++) |
| ✅ | **.NET 데스크톱 개발** (.NET desktop development) |

"C++를 사용한 게임 개발" 선택 후 오른쪽 **설치 세부 정보**:
| 체크 | 항목 |
|---|---|
| ✅ | Unreal Engine용 IDE 지원 (IDE support for Unreal Engine) |
| ✅ | Unreal Engine 디버거 (Unreal Engine debugger) |
| ✅ | MSVC v14.50 – VS 2026 C++ x64/x86 빌드 도구 (최신) |
| ✅ | MSVC v14.50 ATL (x86 및 x64) |
| ✅ | Windows 11 SDK (10.0.22621.0) |
| ✅ | .NET Framework 4.6.2 대상 팩 |
| ⬜ | Unreal Engine 설치 관리자: 런처가 이미 있으면 해제 |

### 5. 프로젝트 열기

1. 클론한 폴더에서 `CELLO.uproject` **우클릭 → Generate Visual Studio project files**
2. `CELLO.uproject` **더블클릭** → "모듈을 다시 빌드할까요?"에 **예** → 처음엔 빌드에 몇 분 걸립니다. 에디터가 뜨면 성공입니다.
3. 코드 작업은 VS에서 **`CELLO.slnx`**를 엽니다.
   - 솔루션 탐색기 **Games → CELLO** 우클릭 → **시작 프로젝트로 설정** (처음 한 번만)
   - 상단 구성이 **Development Editor / Win64**인지 확인 → **F5**로 실행
   - `.sln`도 같은 솔루션입니다(형식만 다름). VS 2026 기본 형식인 `.slnx`를 쓰세요.

### 6. AI 연동 (Unreal MCP)

AI(Claude Code, Codex 등)가 언리얼 에디터를 직접 조작할 수 있게 연결하는 단계입니다. 연결 설정은 저장소에 이미 들어 있어서 처음 한 번 **승인**만 하면 됩니다.

1. `CELLO.uproject`를 열어 **에디터를 켜 둡니다.** 에디터가 켜져 있는 동안에만 AI가 연결됩니다.
2. PowerShell을 열고 프로젝트 폴더로 이동합니다.
   ```
   cd C:\Projects\CELLO
   ```
3. 쓰는 도구를 실행합니다.
   - **Claude Code**: `claude` 입력 → 폴더를 신뢰하냐고 물으면 **Yes** → `unreal-mcp` 서버를 쓸지 물으면 **사용**
   - **Codex**: `codex` 입력 → 프로젝트를 신뢰(trust)하냐고 물으면 **Yes**
4. 확인: 도구 안에서 `/mcp`를 입력해 `unreal-mcp`가 연결됨으로 나오면 끝입니다.

그 외 도구(Cursor 등)는 에디터 **Edit → Editor Preferences → Model Context Protocol → Generate Client Config**로 설정 파일을 만듭니다.

### 7. 작업 기록 훅 설치

커밋할 때 작업 내용이 `history/` 폴더에 자동으로 정리되게 하는 단계입니다. **PC당 한 번만** 하면 됩니다.

PowerShell에서 프로젝트 폴더로 이동한 뒤:
```
powershell -ExecutionPolicy Bypass -File Scripts\install-git-hooks.ps1
```

이후 커밋하면 이런 파일이 자동으로 생기고, `docs(history): ...` 커밋으로 함께 올라갑니다.
```
history\2026-12\2026-12-12_143015_a1b2c3d_feat-sim.md
```
작업 시각 · 작성자 · 브랜치 · 커밋 해시 · **개발 분야** · 작업 내용 · 변경된 파일 목록이 들어 있습니다.

개발 분야는 커밋될 때 자동으로 정해집니다 — `1. 맵 제작` / `2. 자동차 · 자재 · 셀 제작` /
`3. 최적화 로직 · 언리얼 UI` / `4. 웹 개발 · 언리얼 연동`, 어디에도 속하지 않으면 `기타`.
커밋 메시지의 scope(`feat(sim):`)와 변경한 파일 경로로 판단하며, 다르게 분류하고 싶으면
커밋 메시지 본문에 `분야: 맵 제작`처럼 한 줄 적으면 그 값이 우선합니다.

Confluence 정리와 Jira 반영은 Claude Code에서 `/history-sync`를 실행하면 됩니다. Confluence
`07. 개발기록` 하위에 날짜별 페이지로 분야별로 묶여 쌓이고, Jira는 **이미 있는 이슈에만** 붙습니다
— 커밋 메시지에 이슈 키가 있으면 그 이슈, 없으면 분야에 해당하는 에픽(`CELLO-2`~`CELLO-5`)에
그날 커밋을 모은 댓글 1개로 달립니다. 새 이슈를 만들거나 만들지 물어보는 일은 없습니다 (Atlassian MCP 연결 필요, 대상은
`history/sync-config.json`에서 설정). 자세한 내용은 `history/README.md`.

---

## 레벨 작업 시작하기

`.umap`은 머지가 안 되는 바이너리입니다. 그래서 **한 레벨을 여럿이 건드리지 않도록** 폴더가 나뉘어 있습니다.
자세한 구조와 네이밍은 `Content/README.md`.

### 내 실험 레벨 만들기 (바로 가능)

1. 에디터에서 **File → New Level → Basic**
2. **File → Save Current Level As** → `Content/Maps/Dev/<내이름>/L_Dev_<내이름>_01`
   (폴더·파일명은 영문으로)
3. 커밋: `asset(map): <이름> 개인 작업 레벨 추가`

이 폴더는 리뷰 없이 커밋해도 됩니다. 남의 Dev 폴더는 기본적으로 건드리지 않되, 필요하면
담당자와 이야기하고 수정하세요 (같은 `.umap`을 동시에 열면 한쪽 작업이 날아갑니다).

> **AI한테 시켜도 됩니다.** 에디터를 켜 둔 채 "내 Dev 레벨 만들어줘"라고 하면 unreal-mcp로
> 에디터를 조작해 만들어 줍니다. 단 AI가 손댈 수 있는 곳은 **내 Dev 폴더와 내가 담당한
> 서브레벨뿐**입니다. `L_Factory`(퍼시스턴트)나 남의 서브레벨은 사람이 직접 해야 합니다.
> 자세한 범위는 `AGENTS.md`의 "AI가 레벨·에셋을 만들 때".

### 공장 레벨 (팀에서 한 번만 세팅)

담당자 한 명이 아래를 만들고 커밋하면, 그다음부터 각자 **자기 서브레벨만** 열어 작업합니다.

1. **File → New Level → Empty Level** → `Content/Maps/L_Factory`로 저장
2. **Window → Levels** 패널 → `Levels ▾ → Create New...` 로 서브레벨 5개를 만들어
   `Content/Maps/Sub/` 에 저장: `L_Sub_Layout`, `L_Sub_Cells`, `L_Sub_Logistics`,
   `L_Sub_Lighting`, `L_Sub_Gameplay`
3. 각 서브레벨을 **Streaming Method: Always Loaded**로 둡니다 (나중에 필요하면 조정)
4. **Project Settings → Maps & Modes**에서 Editor Startup Map과 Game Default Map을 `L_Factory`로
5. `Content/Maps/Sub/README.md`의 담당자 표를 채워 커밋

### 작업 중 규칙

- 시작 전 **`git pull`**, 끝나면 **바로 커밋·푸시** — 오래 쥐고 있을수록 충돌 위험이 커집니다
- Levels 패널에서 자기 레벨을 더블클릭해 Current Level(파란 글씨)로 만든 뒤 **Save Current Level**
  (`Ctrl+Shift+S` 전체 저장은 남의 레벨까지 저장될 수 있습니다)
- 퍼시스턴트 레벨 `L_Factory` 수정, 서브레벨 추가·제거는 **팀 채팅에 먼저 공지**

---

## 문제 해결

| 증상 | 해결 |
|---|---|
| Generate 또는 빌드 실패 | VS 2026 구성이 빠졌거나 오래된 경우입니다. 4단계를 다시 하세요 |
| F5를 누르면 "이 프로젝트는 만료되었습니다" | 정상입니다. **예**를 누르세요. "다시 표시 안 함"을 체크하면 안 뜹니다 |
| "디버깅을 시작할 수 없습니다" | 시작 프로젝트가 CELLO가 아닙니다. 5단계 3번 |
| `.slnx`가 VS 2022로 열림 | `.slnx` 우클릭 → **연결 프로그램 → 다른 앱 선택 → Visual Studio 2026 → 항상** |
| VS를 닫을 때마다 설치 관리자가 뜸 | `.sln`과 `.slnx`를 동시에 열어 두면 VS 업데이트가 실패해 반복됩니다. 하나만 여세요 |
| 에디터에서 C++ 클래스를 추가하면 Rider가 뜸 | 에디터 **Edit → Editor Preferences → 일반 → 소스 코드 → 소스 코드 에디터**를 **Visual Studio 2026**으로 → 에디터 재시작 |
| 그 밖의 오류 | `C:\Users\<내 계정>\AppData\Local\UnrealBuildTool\Log_GPF.txt` 파일을 팀 채팅에 공유하세요 |

---

## 작업 규칙
커밋 메시지, 브랜치, PR, C++ 규칙은 저장소의 `AGENTS.md` 참고. AI 도구도 이 파일을 따릅니다.
- `main`에 직접 푸시할 수 없습니다. 브랜치를 만들어 작업 → PR → 병합
- PR은 Azure DevOps 웹에서 생성 (GitHub Desktop의 PR 버튼은 동작 안 함)
- 맵/공용 에셋 수정 전 팀 채팅에 공유, 작업 전 항상 Pull
