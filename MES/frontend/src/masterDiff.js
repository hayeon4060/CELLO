// 기준정보 화면: 저장 확인창에 보여 줄 "무엇이 어떻게 바뀌었나"
export const TYPES = ['TR', 'CM', 'FX', 'FN', 'IN']
export const TYPE_NAME = { TR: '트림', CM: '샤시', FX: '유연', FN: '파이널', IN: '검차' }
export const OBJECTIVE = { MAKESPAN: '생산성 최대', SLACK: '납기 여유 최대', SETUP: '공정 전환 최소', BALANCE: '자원 부하 균형' }
export const min = (sec) => Math.round(sec / 60)

export function describeChanges(before, after, models) {
  const out = []
  const name = (m) => models.find((x) => x.model === m)?.model ?? m
  for (const b of after.stdTimes.base) {
    const old = before.stdTimes.base.find((x) => x.model === b.model && x.cellType === b.cellType)
    if (old?.sec !== b.sec) out.push(`차종 ${name(b.model)} · ${TYPE_NAME[b.cellType]} 표준시간 ${old ? min(old.sec) : '—'} → ${min(b.sec)}분`)
  }
  const key = (a) => `${a.option}/${a.cellType}`
  const keys = new Set([...before.stdTimes.optionAdd, ...after.stdTimes.optionAdd].map(key))
  for (const k of keys) {
    const o = before.stdTimes.optionAdd.find((a) => key(a) === k)?.sec ?? 0
    const n = after.stdTimes.optionAdd.find((a) => key(a) === k)?.sec ?? 0
    if (o !== n) out.push(`옵션 ${k.split('/')[0]} · ${TYPE_NAME[k.split('/')[1]]} 가산 ${min(o)} → ${min(n)}분`)
  }
  for (const c of after.cellTypes) {
    const o = before.cellTypes.find((x) => x.cellType === c.cellType)
    if (o.setup.diffPowertrainSec !== c.setup.diffPowertrainSec) out.push(`${c.name} · 셋업(차종 바뀜) ${min(o.setup.diffPowertrainSec)} → ${min(c.setup.diffPowertrainSec)}분`)
    if (c.cellType === 'CM' && o.setup.samePowertrainSec !== c.setup.samePowertrainSec) out.push(`${c.name} · 같은 파워트레인 셋업 ${min(o.setup.samePowertrainSec)} → ${min(c.setup.samePowertrainSec)}분`)
  }
  const LABEL = { agvSpeedMps: 'AGV 속도', workTimeVariationPct: '작업시간 편차', selectDeadline: '아침 선택 마감', defaultObjective: '기본 목적' }
  for (const [k, label] of Object.entries(LABEL)) {
    const o = before.operation[k]
    const n = after.operation[k]
    if (o !== n) out.push(`${label} ${OBJECTIVE[o] ?? o} → ${OBJECTIVE[n] ?? n}`)
  }
  if (JSON.stringify(before.operation.shifts) !== JSON.stringify(after.operation.shifts)) out.push(`근무 시간 ${before.operation.shifts[0].start}~${before.operation.shifts.at(-1).end} → ${after.operation.shifts[0].start}~${after.operation.shifts.at(-1).end}`)
  return out
}

