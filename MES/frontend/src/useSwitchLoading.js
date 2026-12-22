import { useCallback, useEffect, useReducer, useState } from 'react'
import { isWaiting, step } from './switchLoading.js'
import { useTopic } from './useLive.js'

/** 전환 로딩. video는 StreamView에 그대로 넘긴다(key가 바뀌면 영상에 새로 붙는다). runs = 주기적으로 다시 부르는 실행 목록, local = 이 PC의 Unreal 상태(없으면 생략) */
export function useSwitchLoading(runs, local) {
  const [loading, send] = useReducer(step, null)
  useTopic(loading?.runId && `/topic/runs/${loading.runId}/kpi`, (m) => send({ type: 'status', status: m.status }))
  useEffect(() => { if (runs) send({ type: 'runs', runs }) }, [runs])
  useEffect(() => { send({ type: 'local', local }) }, [local])
  const waiting = isWaiting(loading) && loading.phase !== 'sending'
  useEffect(() => {
    if (!waiting) return undefined
    const id = setInterval(() => { if (!document.hidden) send({ type: 'tick' }) }, 1000) // 창을 안 보는 동안은 영상도 안 그려져서 세지 않는다
    return () => clearInterval(id)
  }, [waiting])
  const [tries, setTries] = useState(0)
  const onFrame = useCallback(() => send({ type: 'frame' }), [])
  const video = { key: tries, onFrame: loading?.phase === 'frame' || loading?.phase === 'novideo' ? onFrame : undefined }
  const reconnect = () => { setTries(tries + 1); send({ type: 'reconnect' }) }
  return { loading, send, video, reconnect }
}
