import { useCallback, useEffect, useState } from 'react'
import { api } from './api/client.js'

// GET 하나를 불러오고 다시 부를 수 있게 한다. 늦게 온 이전 path 응답은 버린다.
export function useApi(path) {
  const [state, setState] = useState({ path: null, data: null, error: null })
  const [nonce, setNonce] = useState(0)
  useEffect(() => {
    let alive = true
    api(path).then(
      (data) => alive && setState({ path, data, error: null }),
      (error) => alive && setState({ path, data: null, error }),
    )
    return () => { alive = false }
  }, [path, nonce])
  const reload = useCallback(() => setNonce((n) => n + 1), [])
  const fresh = state.path === path
  return { data: fresh ? state.data : null, error: fresh ? state.error : null, loading: !fresh, reload }
}
