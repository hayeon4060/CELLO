import { useEffect, useState } from 'react'
import './App.css'
import './pages.css'
import { isMock } from './api/client.js'
import DashboardPage from './pages/DashboardPage.jsx'
import PlansPage from './pages/PlansPage.jsx'
import SchedulePage from './pages/SchedulePage.jsx'

const PAGE_VIEW = { dashboard: DashboardPage, plans: PlansPage, schedule: SchedulePage }

const pages = [
  { id: 'dashboard', label: '대시보드', subtitle: '운영 현황', icon: '▦' },
  { id: 'plans', label: '생산계획', subtitle: 'ERP 수신 계획', icon: '▤' },
  { id: 'schedule', label: '스케줄 최적화', subtitle: '조건 · 안 비교', icon: '▣' },
  { id: 'reports', label: '통계·리포트', subtitle: '실행 이력', icon: '▥' },
  { id: 'master', label: '기준정보', subtitle: '공장 설정', icon: '⚙' },
]

function currentPage() {
  const id = window.location.hash.slice(1)
  return pages.some((page) => page.id === id) ? id : 'dashboard'
}

function Status({ name, detail }) {
  return (
    <div className="connection-status">
      <span className="status-dot" aria-hidden="true" />
      <span>{name}</span>
      <small>{detail}</small>
    </div>
  )
}

function App() {
  const [selected, setSelected] = useState(currentPage)
  const page = pages.find((item) => item.id === selected)
  const View = PAGE_VIEW[selected]

  useEffect(() => {
    const syncPage = () => setSelected(currentPage())
    window.addEventListener('hashchange', syncPage)
    return () => window.removeEventListener('hashchange', syncPage)
  }, [])

  return (
    <div className="app-shell">
      <aside className="sidebar">
        <div className="brand">
          <span className="brand-mark">C</span>
          <span><strong>CELLO MES</strong><small>셀 공장 2호 · 디지털 트윈</small></span>
        </div>

        <nav aria-label="메인 메뉴" className="main-nav">
          {pages.map((item) => (
            <a
              key={item.id}
              href={`#${item.id}`}
              className={selected === item.id ? 'nav-link active' : 'nav-link'}
              aria-current={selected === item.id ? 'page' : undefined}
            >
              <span className="nav-icon" aria-hidden="true">{item.icon}</span>
              {item.label}
            </a>
          ))}
        </nav>

        <div className="sidebar-bottom">
          <div className="connection-list" aria-label="연결 상태">
            <Status name="가상 ERP" detail={isMock ? '목업 데이터' : '연결 확인 전'} />
            <Status name="Unreal" detail="영상 연결 전" />
          </div>
          <div className="account-box">
            <span className="account-avatar" aria-hidden="true">김</span>
            {/* shortcut: 로그인 없이 샘플 사용자 고정(X-User 헤더). 로그인 API가 생기면 바꾼다 */}
            <span><strong>김관리</strong><small>admin01</small></span>
          </div>
        </div>
      </aside>

      <div className="workspace">
        <header className="topbar">
          <div><h1>{page.label}</h1><span>{page.subtitle}</span></div>
          <span className="topbar-version">화면 기준 v0.8{isMock ? ' · 목업 데이터' : ''}</span>
        </header>
        <main className={`page-area ${View ? 'has-view' : ''}`} id="main-content">
          {View ? <View /> : <section className="empty-state" aria-labelledby="page-title">
            <span className="empty-icon" aria-hidden="true">{page.icon}</span>
            <h2 id="page-title">{page.label}</h2>
            <p>공통 화면 틀을 적용했어요. 이 화면의 데이터와 기능은 API 연결 후 표시됩니다.</p>
          </section>}
        </main>
      </div>
    </div>
  )
}

export default App
