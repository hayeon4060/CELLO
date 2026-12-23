import { useState } from 'react'
import { RULE_VERSIONS } from '../api/strategy.js'
import { hm, toMin } from '../format.js'
import { GOALS } from '../savedRules.js'

function bump(limit, value, dir, step) {
  if (limit === 'latestCompleteAt') return hm(Math.min(24 * 60 - 10, Math.max(6 * 60, toMin(value) + dir * step)))
  return Math.max(0, value + dir * step)
}

// 계산 조건. 여기서 고치는 값은 "조건 적용"을 눌러야 화면에 쓰인다. onCancel이 있으면(팝업) 취소 버튼도 보인다.
export default function RulesForm({ rules, remembered, busy, error, onApply, onCancel }) {
  const [draft, setDraft] = useState(rules)
  const [remember, setRemember] = useState(remembered)
  const { objectives, limits, ruleVersion } = draft
  const toggle = (key) => setDraft({ ...draft, objectives: GOALS.map((g) => g.key).filter((k) => (k === key ? !objectives.includes(k) : objectives.includes(k))) })
  const move = (g, dir) => setDraft({ ...draft, limits: { ...limits, [g.limit]: bump(g.limit, limits[g.limit], dir, g.step) } })
  return (
    <form className="rules" onSubmit={(e) => { e.preventDefault(); onApply(draft, remember) }}>
      <ul className="goals">
        {GOALS.map((g) => {
          const on = objectives.includes(g.key)
          return (
            <li key={g.key} className={on ? '' : 'off'}>
              <label><input type="checkbox" checked={on} disabled={busy} onChange={() => toggle(g.key)} />{g.label}</label>
              <button type="button" className="step" disabled={!on || busy} onClick={() => move(g, -1)} aria-label={`${g.text} 줄이기`}>−</button>
              <b className="limit-v" title={g.text}>{g.sign} {limits[g.limit]}{g.unit}</b>
              <button type="button" className="step" disabled={!on || busy} onClick={() => move(g, 1)} aria-label={`${g.text} 늘리기`}>+</button>
            </li>
          )
        })}
        <li>
          <span className="rule-name">규칙 버전</span>
          <select value={ruleVersion} disabled={busy} onChange={(e) => setDraft({ ...draft, ruleVersion: e.target.value })} aria-label="규칙 버전" title={RULE_VERSIONS.find((v) => v.value === ruleVersion)?.note}>
            {RULE_VERSIONS.map((v) => <option key={v.value} value={v.value}>{v.label.replace(' (기본)', '')}</option>)}
          </select>
        </li>
      </ul>
      {error && <div className="notice error">계산 실패: {error.message}</div>}
      <div className="rules-foot">
        <label className="remember" title="다음에 열 때도 이 조건으로 시작해요. 공장 전체가 함께 써요"><input type="checkbox" checked={remember} disabled={busy} onChange={() => setRemember(!remember)} />조건 기억하기</label>
        {onCancel && <button type="button" className="btn" onClick={onCancel}>취소</button>}
        <button type="submit" className="btn primary" disabled={busy || !objectives.length} title={objectives.length ? undefined : '목적을 하나 이상 골라 주세요'}>{busy ? <><span className="spin" aria-hidden="true" />계산 중</> : '조건 적용'}</button>
      </div>
    </form>
  )
}
