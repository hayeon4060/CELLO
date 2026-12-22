import { useEffect } from 'react'

export function Card({ title, right, children, className = '' }) {
  return (
    <section className={`card ${className}`}>
      {(title || right) && <header className="card-head"><h2>{title}</h2>{right}</header>}
      {children}
    </section>
  )
}

export function Stat({ label, value, sub, tone }) {
  return (
    <div className={`stat ${tone ?? ''}`}>
      <span className="stat-label">{label}</span>
      <strong className="stat-value">{value}</strong>
      {sub && <span className="stat-sub">{sub}</span>}
    </div>
  )
}

// 확인창: 제목(+오른쪽 작은 설명), 내용, 아래 버튼. Esc나 바깥을 누르면 닫힌다.
export function Dialog({ title, note, onClose, children, footer, wide }) {
  useEffect(() => {
    const onKey = (e) => e.key === 'Escape' && onClose()
    document.addEventListener('keydown', onKey)
    return () => document.removeEventListener('keydown', onKey)
  }, [onClose])
  return (
    <div className="dialog-backdrop" onClick={onClose}>
      <div className={`dialog ${wide ? 'wide' : ''}`} role="dialog" aria-modal="true" aria-label={title} onClick={(e) => e.stopPropagation()}>
        <header className="dialog-head"><h2>{title}</h2>{note && <span className="muted small">{note}</span>}</header>
        <div className="dialog-body">{children}</div>
        {footer && <footer className="dialog-foot">{footer}</footer>}
      </div>
    </div>
  )
}

export function Loading({ error, onRetry }) {
  if (error) return <div className="notice error">불러오지 못했어요: {error.message} {onRetry && <button type="button" className="btn" onClick={onRetry}>다시 시도</button>}</div>
  return <div className="notice">불러오는 중…</div>
}

// 쪽 넘김: ‹ 1 2 3 ›
export function Pager({ page, pages, onPage }) {
  return (
    <nav className="pager" aria-label="쪽 넘김">
      <button type="button" disabled={page === 0} onClick={() => onPage(page - 1)} aria-label="이전 쪽">‹</button>
      {Array.from({ length: pages }, (_, i) => <button type="button" key={i} className={i === page ? 'on' : ''} aria-current={i === page ? 'page' : undefined} onClick={() => onPage(i)}>{i + 1}</button>)}
      <button type="button" disabled={page >= pages - 1} onClick={() => onPage(page + 1)} aria-label="다음 쪽">›</button>
    </nav>
  )
}
