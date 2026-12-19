import { Client } from '@stomp/stompjs'
import { useEffect, useRef, useSyncExternalStore } from 'react'
import { isMock } from './api/client.js'

// 실시간(§12): STOMP 연결 하나를 모든 화면이 같이 쓴다. 끊기면 3초마다 다시 붙는다.
let client = null
let status = isMock ? 'mock' : 'connecting'
const listeners = new Set()
const setStatus = (s) => { status = s; listeners.forEach((l) => l()) }

function getClient() {
  if (client || isMock) return client
  client = new Client({
    // vite 개발 서버가 /ws 를 8080으로 넘겨 준다(vite.config.js)
    brokerURL: `${location.protocol === 'https:' ? 'wss' : 'ws'}://${location.host}/ws`,
    reconnectDelay: 3000,
    onConnect: () => setStatus('open'),
    onWebSocketClose: () => setStatus('closed'),
    onStompError: () => setStatus('closed'),
  })
  client.activate()
  return client
}

export function useLiveStatus() {
  return useSyncExternalStore((l) => { listeners.add(l); return () => listeners.delete(l) }, () => status)
}

// topic을 구독해 메시지(JSON)마다 onMessage를 부른다. 목업 모드에서는 아무것도 안 온다.
export function useTopic(topic, onMessage) {
  const handler = useRef(onMessage)
  useEffect(() => { handler.current = onMessage })
  const live = useLiveStatus()
  useEffect(() => {
    const c = getClient()
    if (!c || !topic || live !== 'open') return undefined
    const sub = c.subscribe(topic, (m) => {
      let body
      try { body = JSON.parse(m.body) } catch { return } // 깨진 메시지는 버린다
      handler.current(body)
    })
    return () => sub.unsubscribe()
  }, [topic, live])
}
