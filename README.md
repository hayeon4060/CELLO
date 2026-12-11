# CELLO

Digital twin for automotive production-plan simulation. Unreal Engine 5.8.4, C++.

## 처음 합류할 때

### 1. 설치
- Unreal Engine **5.8.4** (Epic Games 런처)
- Visual Studio 2022: Visual Studio Installer → **구성 가져오기** → 저장소의 `.vsconfig` 선택
- Git for Windows (최신, Git LFS 포함)
- GitHub Desktop
- Azure DevOps 초대 메일의 Gmail 주소로 Microsoft 계정 생성 → 초대 수락

### 2. GitHub Desktop 설정 (클론 전에)
**File → Options → Advanced → "Use Git Credential Manager" 체크 → Save**
안 하면 푸시/풀 할 때마다 비밀번호를 물어봅니다. 로그인 창이 뜨면 **개인 계정**으로 로그인.

### 3. 클론
GitHub Desktop → **File → Clone repository → URL** 탭
```
https://dev.azure.com/varion1/CELLO/_git/CELLO
```
경로는 짧게 (예: `D:\UnrealProjects\CELLO`).

### 4. 셋업
1. 클론한 폴더의 **`Setup.bat`** 실행 (LFS, 커밋 규칙 훅, 인증 설정)
2. `CELLO.uproject` 우클릭 → **Generate Visual Studio project files**
3. `CELLO.uproject` 더블클릭 → 모듈 리빌드 **예**

## 작업 규칙
커밋 메시지, 브랜치, PR, C++ 규칙은 [`AGENTS.md`](AGENTS.md) 참고. AI 도구도 이 파일을 따릅니다.
- PR은 Azure DevOps 웹에서 생성 (GitHub Desktop의 PR 버튼은 동작 안 함)
- 맵/공용 에셋 수정 전 팀 채팅에 공유, 작업 전 항상 Pull
