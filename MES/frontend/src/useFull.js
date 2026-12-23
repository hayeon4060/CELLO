import { useEffect, useState } from 'react'

// 전체 화면. 브라우저가 막으면 창 안에서만 가득 채운다. Esc로 나온다
export function useFull(ref) {
  const [full, setFull] = useState(false)
  useEffect(() => {
    if (!full) return undefined
    const change = () => { if (!document.fullscreenElement) setFull(false) }
    const key = (e) => { if (e.key === 'Escape' && !document.fullscreenElement) setFull(false) }
    document.addEventListener('fullscreenchange', change)
    window.addEventListener('keydown', key)
    return () => { document.removeEventListener('fullscreenchange', change); window.removeEventListener('keydown', key) }
  }, [full])
  const toggle = () => {
    setFull(!full)
    if (!full) ref.current.requestFullscreen?.().catch(() => {})
    else if (document.fullscreenElement) document.exitFullscreen()
  }
  return [full, toggle]
}
