// 계산기로 낸 예상 KPI와, 같은 계산기에 Unreal 실적을 넣어 낸 실제 KPI(docs/11 §5)를 한 줄씩 견준다
const min = (sec) => `${sec < 0 ? '−' : ''}${Math.round(Math.abs(sec) / 60)}분`
const clock = (sec) => { const m = 360 + Math.ceil(sec / 60); return `${String(Math.floor(m / 60)).padStart(2, '0')}:${String(m % 60).padStart(2, '0')}` }
const count = (unit) => (n) => `${n}${unit}`
const pp = (n) => `${Math.round(n * 10) / 10}%p`

// better: 작을수록 좋으면 -1, 클수록 좋으면 1
const ITEMS = [
  { key: 'last', label: '마지막 완료', get: (k) => k.makespanSec, text: clock, gap: min, better: -1 },
  { key: 'over', label: '22:00 넘김', get: (k) => k.vehicles - k.completedWithin16h, text: count('대'), better: -1 },
  { key: 'late', label: '납기에 늦은 차', get: (k) => k.lateCount, text: count('대'), better: -1 },
  { key: 'slack', label: '가장 빠듯한 차의 납기 여유', get: (k) => k.minSlackSec, text: min, better: 1 },
  { key: 'setups', label: '공정 전환', get: (k) => k.setupCount, text: count('회'), better: -1 },
  { key: 'setupSec', label: '전환에 쓴 시간', get: (k) => k.setupTotalSec, text: min, better: -1 },
  { key: 'spread', label: '셀 가동률 편차', get: (k) => k.cellUtilSpreadPct, text: pp, better: -1 },
]

/** executed가 없으면 실제와 차이는 null */
export function kpiRows(expected, executed) {
  return ITEMS.map(({ key, label, get, text, gap = text, better }) => {
    const plan = get(expected)
    const real = executed ? get(executed) : null
    if (plan == null || real == null) return { key, label, plan: plan == null ? null : text(plan), actual: real == null ? null : text(real), diff: null, worse: false }
    const d = real - plan
    const shown = gap(Math.abs(d))
    const same = /^0(\D|$)/.test(shown) // 반올림하면 0
    return { key, label, plan: text(plan), actual: text(real), diff: same ? '같음' : `${d > 0 ? '+' : '−'}${shown}`, worse: !same && d * better < 0 }
  })
}
