# 개인 작업 레벨

자기 이름으로 폴더를 만들어 그 안에서 자유롭게 작업한다.

```
Content/Maps/Dev/
  홍길동/            ← 영문으로: hongildong/
    L_Dev_hongildong_01.umap
```

- 폴더명·파일명은 **영문**으로. 자기 이름을 알아볼 수 있으면 된다.
- 이 폴더 안은 리뷰 없이 커밋해도 된다. 남의 폴더는 기본적으로 건드리지 않되,
  필요하면 담당자와 이야기하고 수정한다 (`.umap`은 머지가 안 되니 동시에 열지 않도록 조율).
- 패키징 대상이 아니다. 실험·테스트용.
- 쓸 만한 결과가 나오면 액터를 복사해 담당 서브레벨(`Content/Maps/Sub/`)로 옮긴다.

## 레벨 만드는 법

1. 에디터 **File → New Level → Basic** (또는 Empty Level)
2. **File → Save Current Level As** → `Content/Maps/Dev/<내이름>/L_Dev_<내이름>_01`
3. 커밋: `asset(map): <이름> 개인 작업 레벨 추가`

> `.umap`은 머지가 안 된다. 커밋 전 `git pull`, 작업 후 바로 커밋·푸시해서 오래 쥐고 있지 않는다.
