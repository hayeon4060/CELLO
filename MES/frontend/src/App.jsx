import { useEffect, useState } from 'react'
import './App.css'
import './pages.css'
import { currentUser, isMock, logout } from './api/client.js'
import Icon from './components/Icon.jsx'
import ComparePage from './pages/ComparePage.jsx'
import DashboardPage from './pages/DashboardPage.jsx'
import LoginPage from './pages/LoginPage.jsx'
import MasterPage from './pages/MasterPage.jsx'
import PlansPage from './pages/PlansPage.jsx'
import SchedulePage from './pages/SchedulePage.jsx'
import StatsPage from './pages/StatsPage.jsx'
import { TopbarContext } from './topbarContext.js'
import { useApi } from './useApi.js'

const pages = [
  { id: 'dashboard', label: '대시보드', title: '대시보드 · 운영 현황', View: DashboardPage },
  { id: 'plans', label: '생산계획', title: '생산계획', View: PlansPage },
  { id: 'schedule', label: '스케줄 최적화', title: '스케줄 최적화', View: SchedulePage },
  { id: 'compare', label: '계산·실제 비교', title: '목적별 백엔드 계산과 Unreal 실제', View: ComparePage },
  { id: 'reports', label: '통계·리포트', title: '통계·리포트', View: StatsPage },
  { id: 'master', label: '기준정보', title: '기준정보', View: MasterPage },
]
// Unreal은 실행 지시를 몇 초마다 물어보거나 실적을 보낸다. 그 마지막 연락이 10초 안이면 연결된 것으로 본다.
function unrealStatus({ data, error }) {
  if (isMock) return ['정상', '1초 전 수신', 'ok']
  if (error) return ['확인 불가', '서버 연결 끊김', 'bad']
  if (!data) return ['확인 중', '', 'warn']
  return data.unrealSilentSec != null && data.unrealSilentSec <= 10 ? ['연결됨', '', 'ok'] : ['연결 안 됨', '', 'warn']
}
function UnrealStatus() {
  const current = useApi('/operations/current')
  const { reload } = current
  useEffect(() => {
    if (isMock) return undefined
    const id = setInterval(reload, 5000)
    return () => clearInterval(id)
  }, [reload])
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
            {/* shortcut: ERP 수신 상태 API가 없어 00:00 자동 수신으로 적는다. 수신 실패를 받게 되면 여기서 바꾼다 */}
            <Status name="가상 ERP" state="정상" detail="00:00 수신" tone="ok" />
            <UnrealStatus />
          </div>
          <div className="account-box">
            <span className="account-avatar" aria-hidden="true">{user.name.slice(0, 1)}</span>
            <span><strong>{user.name} <small className="inline">{user.role}</small></strong><small>{user.id} · {new Date(user.loginAt).toTimeString().slice(0, 5)} 로그인</small></span>
          </div>
          <button type="button" className="btn logout" onClick={() => { logout(); setUser(null) }}><Icon name="logout" size={16} /> 로그아웃</button>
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
