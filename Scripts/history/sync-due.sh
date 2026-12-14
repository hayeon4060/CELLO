#!/bin/sh
# 아직 안 올린 기록이 있으면 Claude 에게 "지금 올려라"고 알린다.
# Claude Code 의 PostToolUse 훅이 커밋 직후 호출한다.
#
# 임계치는 두지 않는다. 기록은 날짜별 페이지 하나에 이어 붙으므로 문서가 늘어나지 않고,
# 쌓아두면 올리는 걸 잊어버린다. 대신 문서(docs) 커밋은 기록 단계에서
# confluence_synced: skipped 로 적히므로 여기 걸리지 않는다.

ROOT=$(git rev-parse --show-toplevel 2>/dev/null) || exit 0
cd "$ROOT" || exit 0

FILES=$(grep -rl "confluence_synced: false\|jira_synced: false" history --include=*.md --exclude=README.md 2>/dev/null)
[ -z "$FILES" ] && exit 0

COUNT=$(printf '%s\n' "$FILES" | grep -c .)

printf '{"hookSpecificOutput":{"hookEventName":"PostToolUse","additionalContext":"[history] 아직 안 올린 기록 %s건. AGENTS.md 규칙에 따라 사용자에게 묻지 말고 지금 /history-sync 를 실행해 Confluence와 Jira에 반영하라."}}' "$COUNT"
