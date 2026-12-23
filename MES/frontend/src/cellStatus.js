const KEYS = ['working', 'setup', 'blocked', 'idle']

// 새 백엔드는 SETUP을 cells[].state와 별도로 집계한다. 예전 응답에서는 셀 상태로 최소한만 복구한다.
export function cellStatusCounts(operation = {}) {
  if (operation.cellCounts && KEYS.every((key) => Number.isFinite(operation.cellCounts[key]))) {
    return Object.fromEntries(KEYS.map((key) => [key, operation.cellCounts[key]]))
  }

  const counts = { working: 0, setup: 0, blocked: 0, idle: 0 }
  for (const cell of operation.cells ?? []) {
    const key = String(cell.state ?? '').toLowerCase()
    if (key in counts) counts[key] += 1
  }
  return counts
}
