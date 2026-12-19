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

export function Dialog({ title, onClose, children, footer, wide }) {
  return (
    <div className="dialog-backdrop" onClick={onClose}>
      <div className={`dialog ${wide ? 'wide' : ''}`} role="dialog" aria-modal="true" aria-label={title} onClick={(e) => e.stopPropagation()}>
        <header className="dialog-head"><h2>{title}</h2><button type="button" className="icon-btn" onClick={onClose} aria-label="닫기">✕</button></header>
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
