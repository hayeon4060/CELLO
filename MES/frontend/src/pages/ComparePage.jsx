import { PLAN_DATE } from '../api/client.js'
import GoalCompare from '../components/GoalCompare.jsx'
import { Loading } from '../components/ui.jsx'
import { useApi } from '../useApi.js'
import { useUnrealRuns } from '../useUnrealRuns.js'

// 목적마다 백엔드 계산과 Unreal 실제의 총 공정 시간을 한 표에서 본다. 줄을 누르면 아래에 어디서 달라졌는지 나온다.
export default function ComparePage() {
  const { runs, running, error, reload } = useUnrealRuns()
  const latest = useApi(`/calculations/latest?planDate=${PLAN_DATE}`)
  if (!runs) return <Loading error={error} onRetry={reload} />
  return <div className="page stats"><GoalCompare runs={runs} running={running} calc={latest.data} /></div>
}
