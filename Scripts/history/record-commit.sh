#!/bin/sh
# CELLO — 커밋 1건을 history/ 아래 마크다운 문서로 기록한다.
# post-commit 훅에서 호출된다. 어떤 경우에도 커밋 자체를 실패시키지 않는다.
#
#   record-commit.sh            HEAD 를 기록한다(훅이 쓰는 방식, 자동 커밋까지).
#   record-commit.sh <commit>   지난 커밋을 나중에 채워 넣는다(자동 커밋은 하지 않는다).

[ -n "$CELLO_HISTORY_HOOK" ] && exit 0

ROOT=$(git rev-parse --show-toplevel 2>/dev/null) || exit 0
GITDIR=$(git rev-parse --git-dir 2>/dev/null) || exit 0

REF=${1:-HEAD}
git rev-parse --verify -q "$REF" >/dev/null 2>&1 || exit 0

SUBJECT=$(git log -1 "$REF" --pretty=%s 2>/dev/null) || exit 0
[ -z "$SUBJECT" ] && exit 0

# 훅이 만든 기록 커밋 자체는 다시 기록하지 않는다(무한 루프 방지).
# 제목이 아니라 "건드린 파일"로 판정한다 — history/<YYYY-MM>/*.md 만 바꾼 커밋이면 건너뛴다.
# 다른 파일이 한 개라도 섞여 있으면 사람이 한 작업이므로 기록한다.
OTHER_FILES=$(git show --format= --name-only -M "$REF" 2>/dev/null | grep -v "^history/[0-9]\{4\}-[0-9]\{2\}/.*[.]md$" | grep -c .)
[ "${OTHER_FILES:-0}" -eq 0 ] && exit 0

# 기능 끄기: git config cello.history.enabled false
[ "$(git config --get cello.history.enabled)" = "false" ] && exit 0

HASH=$(git log -1 "$REF" --pretty=%H)
SHORT=$(git log -1 "$REF" --pretty=%h)
AUTHOR=$(git log -1 "$REF" --pretty='%an <%ae>')
DATE_ISO=$(git log -1 "$REF" --date=iso-strict --pretty=%ad)
DATE_DAY=$(git log -1 "$REF" --date=format:'%Y-%m-%d' --pretty=%ad)
DATE_MONTH=$(git log -1 "$REF" --date=format:'%Y-%m' --pretty=%ad)
DATE_TIME=$(git log -1 "$REF" --date=format:'%H%M%S' --pretty=%ad)
DATE_HUMAN=$(git log -1 "$REF" --date=format:'%Y-%m-%d %H:%M:%S' --pretty=%ad)
BODY=$(git log -1 "$REF" --pretty=%b)
PARENTS=$(git log -1 "$REF" --pretty=%P | wc -w | tr -d ' ')

BRANCH=$(git symbolic-ref --short -q HEAD || echo "(detached)")

# <type>(<scope>): <subject> 파싱
TYPE=$(printf '%s' "$SUBJECT" | sed -n 's/^\([a-z]\{1,12\}\)\(([^)]*)\)\{0,1\}!\{0,1\}:.*$/\1/p')
SCOPE=$(printf '%s' "$SUBJECT" | sed -n 's/^[a-z]\{1,12\}(\([^)]*\))!\{0,1\}:.*$/\1/p')
[ -z "$TYPE" ] && TYPE="chore"

# Jira 이슈 키 / Azure Boards 작업 항목
# Jira 이슈 키: sync-config.json 의 projectKey 로 좁힌다.
# (안 좁히면 UTF-8, AGV-3, LOD-2 같은 게 이슈 키로 잘못 잡힌다.)
# 찾는 곳은 제목과, 본문의 "Jira:" 같은 꼬리말 줄뿐이다 — 본문 설명에 예시로 적은
# 키("CELLO-2~5와 1:1로 맞는다")까지 주워 엉뚱한 이슈에 댓글이 달리는 것을 막는다.
JIRA_PROJECT=$(sed -n 's/.*"projectKey"[^"]*"\([A-Z][A-Z0-9]*\)".*/\1/p' "$ROOT/history/sync-config.json" 2>/dev/null | head -1)
[ -z "$JIRA_PROJECT" ] && JIRA_PROJECT='[A-Z][A-Z0-9]{1,9}'
JIRA_TRAILERS=$(printf '%s\n' "$BODY" | sed -n 's/^[ 	]*\(Jira\|JIRA\|jira\|Refs\|Ref\|Closes\|Fixes\|이슈\)[ 	]*[:：][ 	]*\(.*\)$/\2/p')
JIRA_KEYS=$(printf '%s\n%s' "$SUBJECT" "$JIRA_TRAILERS" | grep -oE "${JIRA_PROJECT}-[0-9]+" | sort -u | tr '\n' ' ' | sed 's/ *$//')
AB_ITEMS=$(printf '%s\n%s' "$SUBJECT" "$BODY" | grep -oE 'AB#[0-9]+' | sort -u | tr '\n' ' ' | sed 's/ *$//')

OUTDIR="$ROOT/history/$DATE_MONTH"
mkdir -p "$OUTDIR" || exit 0

SLUG=$(printf '%s' "$TYPE${SCOPE:+-$SCOPE}" | tr -cd 'A-Za-z0-9-')
OUTFILE="$OUTDIR/${DATE_DAY}_${DATE_TIME}_${SHORT}_${SLUG}.md"
RELFILE="history/$DATE_MONTH/$(basename "$OUTFILE")"

TMPDIR_H=$(mktemp -d 2>/dev/null) || exit 0
git show --format= --name-status -M "$HASH" > "$TMPDIR_H/ns" 2>/dev/null
git show --format= --numstat  -M "$HASH" > "$TMPDIR_H/nu" 2>/dev/null
SHORTSTAT=$(git show --format= --shortstat -M "$HASH" 2>/dev/null | sed 's/^ *//')
[ -z "$SHORTSTAT" ] && SHORTSTAT="변경 파일 없음"

# ---- 개발 분야 분류 -------------------------------------------------------
# 04. 개발의 네 분야 중 하나로 분류하고, 어디에도 속하지 않으면 "기타".
# 우선순위: 커밋 본문의 "분야:" 지정 > 커밋 scope > 변경된 파일 경로 > 기타
area_name() {
	case "$1" in
		map)   printf '1. 맵 제작' ;;
		asset) printf '2. 자동차 · 자재 · 셀 제작' ;;
		logic) printf '3. 최적화 로직 · 언리얼 UI' ;;
		web)   printf '4. 웹 개발 · 언리얼 연동' ;;
		*)     printf '기타' ;;
	esac
}

AREA_ID=""
AREA_SOURCE=""

# 1) 커밋 본문 지정: "분야: 맵 제작" / "Area: map"
AREA_HINT=$(printf '%s' "$BODY" | sed -n 's/^[ 	]*\(분야\|Area\|AREA\|area\)[ 	]*[:：][ 	]*\(.*\)$/\2/p' | head -1)
if [ -n "$AREA_HINT" ]; then
	case "$AREA_HINT" in
		*맵*|*레벨*|*map*|*Map*|*MAP*)                       AREA_ID=map ;;
		*자동차*|*자재*|*셀*|*에셋*|*asset*|*Asset*)          AREA_ID=asset ;;
		*최적화*|*로직*|*UI*|*ui*|*logic*|*Logic*)            AREA_ID=logic ;;
		*웹*|*연동*|*web*|*Web*)                             AREA_ID=web ;;
		*기타*|*etc*|*Etc*|*other*)                          AREA_ID=etc ;;
	esac
	[ -n "$AREA_ID" ] && AREA_SOURCE="커밋 메시지 지정"
fi

# 2) 커밋 scope
if [ -z "$AREA_ID" ] && [ -n "$SCOPE" ]; then
	case "$(printf '%s' "$SCOPE" | tr 'A-Z' 'a-z')" in
		map|maps|level|levels|world|layout|factory|env|environment|light|lighting|nav) AREA_ID=map ;;
		asset|assets|mesh|meshes|vehicle|veh|car|model|models|art|material|mat|anim|animation|cell|cells|prop|props) AREA_ID=asset ;;
		sim|simulation|kpi|logistics|agv|arm|opt|optimize|optimization|sched|scheduler|ui|hud|umg|widget|core|data|gameplay|player) AREA_ID=logic ;;
		web|api|bridge|net|network|http|server|dashboard|front|frontend|backend) AREA_ID=web ;;
	esac
	[ -n "$AREA_ID" ] && AREA_SOURCE="scope: $SCOPE"
fi

# 3) 변경된 파일 경로 (가장 많이 걸린 분야를 택한다)
if [ -z "$AREA_ID" ] && [ -s "$TMPDIR_H/nu" ]; then
	n_map=0; n_asset=0; n_logic=0; n_web=0
	while IFS="$(printf '	')" read -r _add _del path; do
		[ -z "$path" ] && continue
		case "$path" in
			Content/Maps/*|Content/Levels/*|Content/Environment/*|*.umap|Source/CELLO/Map*|Source/CELLO/Level*|Source/CELLO/World*)
				n_map=$((n_map+1)) ;;
			Content/Vehicles/*|Content/Cells/*|Content/Meshes/*|Content/Materials/*|Content/Art/*|Content/Characters/*|Content/Props/*|Content/Logistics/*)
				n_asset=$((n_asset+1)) ;;
			Web/*|web/*|Source/CELLO/Web*|Source/CELLO/Api*|Source/CELLO/Network*|Source/CELLO/Http*)
				n_web=$((n_web+1)) ;;
			Source/CELLO/*)
				n_logic=$((n_logic+1)) ;;
			Content/*)
				n_asset=$((n_asset+1)) ;;
		esac
	done < "$TMPDIR_H/nu"
	best=0
	[ "$n_map"   -gt "$best" ] && { best=$n_map;   AREA_ID=map; }
	[ "$n_asset" -gt "$best" ] && { best=$n_asset; AREA_ID=asset; }
	[ "$n_logic" -gt "$best" ] && { best=$n_logic; AREA_ID=logic; }
	[ "$n_web"   -gt "$best" ] && { best=$n_web;   AREA_ID=web; }
	[ -n "$AREA_ID" ] && AREA_SOURCE="변경 파일 경로"
fi

[ -z "$AREA_ID" ] && { AREA_ID=etc; AREA_SOURCE="해당 분야 없음"; }
AREA=$(area_name "$AREA_ID")

# 이 분야가 붙을 Jira 이슈 (history/sync-config.json 의 areaIssues). 비어 있으면 Jira 생략.
AREA_ISSUE=$(sed -n "s/.*\"$AREA\"[^\"]*\"\([A-Z][A-Z0-9]*-[0-9]*\)\".*/\1/p" "$ROOT/history/sync-config.json" 2>/dev/null | head -1)

{
	printf -- '---\n'
	printf 'commit: %s\n' "$HASH"
	printf 'short: %s\n' "$SHORT"
	printf 'author: %s\n' "$AUTHOR"
	printf 'date: %s\n' "$DATE_ISO"
	printf 'branch: %s\n' "$BRANCH"
	printf 'type: %s\n' "$TYPE"
	printf 'scope: %s\n' "$SCOPE"
	printf 'area: %s\n' "$AREA"
	printf 'area_id: %s\n' "$AREA_ID"
	printf 'jira_keys: %s\n' "$JIRA_KEYS"
	printf 'azure_boards: %s\n' "$AB_ITEMS"
	printf 'merge: %s\n' "$([ "$PARENTS" -gt 1 ] 2>/dev/null && echo true || echo false)"
	# 문서(docs) 커밋은 Confluence에 올리지 않는다 — 개발 로그에 섞이면 읽기 어려워진다.
	if [ "$TYPE" = "docs" ]; then
		printf 'confluence_synced: skipped\n'
	else
		printf 'confluence_synced: false\n'
	fi
	printf 'confluence_url:\n'
	# 이슈 키도 없고 분야에 대응하는 이슈도 없으면 Jira는 처음부터 대상이 아니다.
	# (대기로 두면 영영 안 끝나는 알림만 남는다.)
	if [ -z "$JIRA_KEYS" ] && [ -z "$AREA_ISSUE" ]; then
		printf 'jira_synced: skipped\n'
	else
		printf 'jira_synced: false\n'
	fi
	printf 'jira_issue:\n'
	printf -- '---\n\n'

	printf '# %s\n\n' "$SUBJECT"
	printf '| 항목 | 값 |\n|---|---|\n'
	printf '| 작업 시각 | %s |\n' "$DATE_HUMAN"
	printf '| 작성자 | %s |\n' "$(git log -1 "$REF" --pretty=%an)"
	printf '| 브랜치 | `%s` |\n' "$BRANCH"
	printf '| 커밋 | `%s` |\n' "$SHORT"
	printf '| 개발 분야 | **%s** (%s) |\n' "$AREA" "$AREA_SOURCE"
	printf '| 분류 | %s%s |\n' "$TYPE" "${SCOPE:+ / $SCOPE}"
	[ -n "$JIRA_KEYS" ] && printf '| Jira | %s |\n' "$JIRA_KEYS"
	[ -n "$AB_ITEMS" ] && printf '| Azure Boards | %s |\n' "$AB_ITEMS"
	printf '\n## 작업 내용\n\n'
	if [ -n "$(printf '%s' "$BODY" | tr -d '[:space:]')" ]; then
		# 분야 지정 꼬리말은 표의 "개발 분야" 칸에 이미 있으니 본문에서는 뺀다.
		printf '%s\n' "$BODY" | sed '/^[ \t]*\(분야\|Area\|AREA\|area\)[ \t]*[:：]/d'
	else
		printf '%s\n' "$SUBJECT"
	fi

	printf '\n## 변경사항\n\n%s\n\n' "$SHORTSTAT"
	if [ -s "$TMPDIR_H/nu" ]; then
		printf '| 상태 | 파일 | 추가 | 삭제 |\n|---|---|---:|---:|\n'
		awk -F'\t' '
			NR==FNR { if (NF >= 2) st[$NF] = $1; next }
			NF >= 3 {
				s = ($3 in st) ? st[$3] : "?"
				printf "| %s | `%s` | %s | %s |\n", s, $3, $1, $2
			}
		' "$TMPDIR_H/ns" "$TMPDIR_H/nu"
	fi

	printf '\n## 동기화 상태\n\n'
	if [ "$TYPE" = "docs" ]; then
		printf -- '- Confluence: 생략 (문서 커밋)\n'
	else
		printf -- '- Confluence: 대기\n'
	fi
	if [ -z "$JIRA_KEYS" ] && [ -z "$AREA_ISSUE" ]; then
		printf -- '- Jira: 생략 (대응 이슈 없음)\n\n'
	else
		printf -- '- Jira: 대기\n\n'
	fi
	printf '<!-- 동기화는 Claude Code에서 `/history-sync` 실행 시 처리된다. -->\n'
} > "$OUTFILE" 2>/dev/null

rm -rf "$TMPDIR_H"
[ -s "$OUTFILE" ] || exit 0
printf '[history] %s\n' "$RELFILE"

# 히스토리 문서를 별도 커밋으로 남긴다: git config cello.history.autocommit false 로 끌 수 있다.
[ -n "$1" ] && exit 0   # 과거 커밋 채워 넣기: 파일만 만들고 커밋은 사람이 한다
[ "$(git config --get cello.history.autocommit)" = "false" ] && exit 0
# rebase / cherry-pick / merge 진행 중에는 커밋하지 않는다.
for d in rebase-merge rebase-apply CHERRY_PICK_HEAD MERGE_HEAD REVERT_HEAD BISECT_LOG; do
	[ -e "$GITDIR/$d" ] && exit 0
done

MSG="docs(history): $SHORT 작업 기록 추가"
CELLO_HISTORY_HOOK=1 git add -- "$RELFILE" >/dev/null 2>&1 \
	&& CELLO_HISTORY_HOOK=1 git commit -q --no-verify -m "$MSG" -- "$RELFILE" >/dev/null 2>&1
exit 0
