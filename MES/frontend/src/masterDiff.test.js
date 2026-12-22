import assert from 'node:assert/strict'
import { test } from 'node:test'
import { describeChanges } from './masterDiff.js'

const before = {
  stdTimes: { base: [{ model: 'C', cellType: 'TR', sec: 1560 }], optionAdd: [{ option: 'ADAS', cellType: 'FX', model: null, sec: 600 }] },
  cellTypes: [{ cellType: 'CM', name: '샤시 메리지', setup: { samePowertrainSec: 300, diffPowertrainSec: 600 } }],
  operation: { agvSpeedMps: 0.4, workTimeVariationPct: 0, selectDeadline: '05:50', defaultObjective: 'MAKESPAN', shifts: [{ start: '06:00', end: '14:00' }, { start: '14:00', end: '22:00' }] },
}

test('바뀐 값만 사람이 읽는 문장으로 나온다', () => {
  const after = structuredClone(before)
  after.stdTimes.base[0].sec = 1620
  after.stdTimes.optionAdd = [] // 가산 0으로 지움
  after.cellTypes[0].setup.samePowertrainSec = 240
  after.operation.defaultObjective = 'SETUP'
  assert.deepEqual(describeChanges(before, after, [{ model: 'C' }]), [
    '차종 C · 트림 표준시간 26 → 27분',
    '옵션 ADAS · 유연 가산 10 → 0분',
    '샤시 메리지 · 같은 파워트레인 셋업 5 → 4분',
    '기본 목적 생산성 최대 → 공정 전환 최소',
  ])
  assert.deepEqual(describeChanges(before, structuredClone(before), []), [])
})
