import { useEffect, useState } from 'react'
import './App.css'
import './pages.css'
import { currentUser, isMock, logout } from './api/client.js'
import Icon from './components/Icon.jsx'
import DashboardPage from './pages/DashboardPage.jsx'
import LoginPage from './pages/LoginPage.jsx'
import MasterPage from './pages/MasterPage.jsx'
import SchedulePage from './pages/SchedulePage.jsx'
import StatsPage from './pages/StatsPage.jsx'
import { TopbarContext } from './topbarContext.js'
import { isUnrealLinked, noteUnrealReport } from './unrealLink.js'
import { useApi } from './useApi.js'
import { useTopic } from './useLive.js'

const pages = [
  { id: 'dashboard', label: '대시보드', title: '대시보드 · 운영 현황', View: DashboardPage },
  { id: 'schedule', label: '스케줄 최적화', title: '스케줄 최적화', View: SchedulePage },
  { id: 'reports', label: '통계·리포트', title: '통계·리포트', View: StatsPage },
  { id: 'master', label: '기준정보', title: '기준정보', View: MasterPage },
]
function unrealStatus({ data, error }) {
  if (isMock) return ['정상', '1초 전 수신', 'ok']
  if (error) return ['확인 불가', '서버 연결 끊김', 'bad']
  if (!data) return ['확인 중', '', 'warn']
  return isUnrealLinked(data.unrealSilentSec) ? ['연결됨', '', 'ok'] : ['연결 안 됨', '', 'warn']
}
function UnrealStatus() {
  const current = useApi('/operations/current')
  const active = useApi('/runs/active')
  const { reload } = current
  const { reload: reloadActive } = active
  useTopic(active.data && `/topic/runs/${active.data.runId}/kpi`, (m) => { if (m.status === 'RUNNING') noteUnrealReport() }) // 끝내기는 웹에서도 보내므로 뺀다
  useEffect(() => {
    if (isMock) return undefined
    const id = setInterval(() => { reload(); reloadActive() }, 5000)
    return () => clearInterval(id)
  }, [reload, reloadActive])
  const [state, detail, tone] = unrealStatus(current)
  return <Status name="Unreal" state={state} detail={detail} tone={tone} />
}

function currentPage() {
  const id = window.location.hash.slice(1)
  return pages.some((page) => page.id === id) ? id : 'dashboard'
}

function Status({ name, state, detail, tone }) {
  return (
    <div className="connection-status">
      <span className={`status-dot ${tone}`} aria-hidden="true" />
      <span>{name} {state}</span>
      {detail && <small>· {detail}</small>}
    </div>
  )
}

function App() {
  const [selected, setSelected] = useState(currentPage)
  const [user, setUser] = useState(currentUser)
  const [slot, setSlot] = useState(null)
  const page = pages.find((item) => item.id === selected)
  const View = page.View

  useEffect(() => {
    const syncPage = () => setSelected(currentPage())
    window.addEventListener('hashchange', syncPage)
    return () => window.removeEventListener('hashchange', syncPage)
  }, [])

  if (!user) return <LoginPage onLogin={(u) => { setUser(u); window.location.hash = 'dashboard' }} />

  return (
    <div className="app-shell">
      <aside className="sidebar">
        <div className="brand">
          <span className="brand-mark">C</span>
          <span><strong>CELLO MES</strong><small>셀 공장 2호 · 디지털 트윈</small></span>
        </div>

        <nav aria-label="메인 메뉴" className="main-nav">
          {pages.map((item) => (
            <a key={item.id} href={`#${item.id}`} className={selected === item.id ? 'nav-link active' : 'nav-link'} aria-current={selected === item.id ? 'page' : undefined}>
              <span className="nav-icon"><Icon name={item.id} /></span>
              {item.label}
            </a>
          ))}
        </nav>

        <div className="sidebar-bottom">
          <div className="connection-list" aria-label="연결 상태">
            <UnrealStatus />
          </div>
          <div className="account-box">
            <span className="account-avatar" aria-hidden="true">{user.name.slice(0, 1)}</span>
            <span className="account-name" title={`${user.id} · ${new Date(user.loginAt).toTimeString().slice(0, 5)} 로그인`}><strong>{user.name}</strong> <small>{user.role}</small></span>
            <button type="button" className="logout" onClick={() => { logout(); setUser(null) }} aria-label="로그아웃" title="로그아웃"><Icon name="logout" size={16} /></button>
          </div>
        </div>
      </aside>

      <div className="workspace">
        <header className="topbar">
          <h1>{page.title}</h1>
          <div className="topbar-right">
            <span ref={setSlot} className="topbar-slot" />
            {isMock && <span className="sample-pill">샘플 데이터</span>}
          </div>
        </header>
        <TopbarContext.Provider value={slot}>
          <main className="page-area has-view" id="main-content">
            <View key={selected} />
          </main>
        </TopbarContext.Provider>
      </div>
    </div>
  )
}

export default App
