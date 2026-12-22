import { useState } from 'react'
import { login } from '../api/client.js'

export default function LoginPage({ onLogin }) {
  const [id, setId] = useState('admin01')
  const [pw, setPw] = useState('')
  const [error, setError] = useState('')
  function submit(e) {
    e.preventDefault()
    if (!id.trim() || !pw) return setError('아이디와 비밀번호를 넣어 주세요')
    onLogin(login(id.trim()))
  }
  return (
    <main className="login">
      <form className="card login-card" onSubmit={submit}>
        <div className="brand"><span className="brand-mark">C</span><span><strong>CELLO MES</strong><small>셀 공장 2호 · 디지털 트윈</small></span></div>
        <label className="field">아이디 <input value={id} onChange={(e) => setId(e.target.value)} autoComplete="username" /></label>
        <label className="field">비밀번호 <input type="password" value={pw} onChange={(e) => setPw(e.target.value)} autoComplete="current-password" /></label>
        {error && <p className="bad-text small" role="alert">{error}</p>}
        <button type="submit" className="btn primary block">로그인</button>
        <p className="muted small">시연용: 비밀번호는 아직 확인하지 않아요(로그인 API 준비 전).</p>
      </form>
    </main>
  )
}
