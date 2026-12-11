import React, { useEffect, useState } from 'react';
import { createRoot } from 'react-dom/client';
import { ArrowRight, Check, CheckCircle2, ChevronRight, Gamepad2, Link2, LoaderCircle, LogOut, ShieldCheck, Smartphone, Timer, X } from 'lucide-react';
import { api, secondsLeft, statusLabels, type DeviceRequest, type User } from './api';
import './style.css';

type Device = { id: string | number; created_at?: number | string; expires_at?: number | string; label?: string };
export function App() {
  const [approvalToken] = useState(() => decodeURIComponent(window.location.hash.slice(1)));
  const [request, setRequest] = useState<DeviceRequest | null>(null);
  const [token, setToken] = useState('');
  const [user, setUser] = useState<User | null>(null);
  const [register, setRegister] = useState(false);
  const [email, setEmail] = useState('');
  const [password, setPassword] = useState('');
  const [code, setCode] = useState('');
  const [confirmed, setConfirmed] = useState(false);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [notice, setNotice] = useState('');
  const [devices, setDevices] = useState<Device[]>([]);
  const [now, setNow] = useState(Date.now());
  const left = request ? secondsLeft(request.expires_at, now) : 0;
  const pending = !!request && request.status === 'pending' && left > 0;
  useEffect(() => {
    if (approvalToken) window.history.replaceState(null, '', window.location.pathname);
    const t = window.setInterval(() => setNow(Date.now()), 1000);
    return () => window.clearInterval(t);
  }, [approvalToken]);
  useEffect(() => {
    if (!approvalToken || !token) return;
    let active = true;
    const inspect = () => api<DeviceRequest>('/auth/qr/inspect', { approval_token: approvalToken }, token).then(r => { if (active) setRequest(r); }).catch(e => { if (active) setError(e instanceof Error ? e.message : '요청을 확인할 수 없습니다.'); });
    void inspect();
    const t = window.setInterval(inspect, 4000);
    return () => { active = false; window.clearInterval(t); };
  }, [approvalToken, token]);
  const refreshDevices = async (session: string) => {
    const r = await api<{ items: Device[] } | Device[]>('/me/devices', undefined, session);
    setDevices(Array.isArray(r) ? r : r.items);
  };
  async function authenticate(e: React.FormEvent) {
    e.preventDefault(); setError(''); setBusy(true);
    try {
      const r = await api<{ session_token: string; user: User }>(register ? '/auth/register' : '/auth/login', { email, password });
      setToken(r.session_token); setUser(r.user); setPassword('');
      await refreshDevices(r.session_token);
    } catch (e) { setError(e instanceof Error ? e.message : '네트워크 오류입니다.'); }
    finally { setBusy(false); }
  }
  async function decide(approve: boolean) {
    setBusy(true); setError('');
    try {
      await api(approve ? '/auth/qr/approve' : '/auth/qr/reject', { approval_token: approvalToken, ...(approve ? { approve: true } : {}), user_code: code.trim() }, token);
      setRequest(r => r ? { ...r, status: approve ? 'approved' : 'rejected' } : r);
      setNotice(approve ? 'PSP가 승인을 확인하면 자동으로 로그인됩니다.' : '이 PSP에는 계정 접근 권한이 발급되지 않습니다.');
      await refreshDevices(token);
    } catch (e) { setError(e instanceof Error ? e.message : '연결에 실패했습니다.'); }
    finally { setBusy(false); }
  }
  async function logout() {
    setBusy(true); setError('');
    try { await api('/auth/logout', {}, token); setToken(''); setUser(null); setDevices([]); setNotice('웹 계정에서 로그아웃했습니다.'); }
    catch (e) { setError(e instanceof Error ? e.message : '로그아웃 요청에 실패했습니다.'); }
    finally { setBusy(false); }
  }
  async function revoke(id: string | number) {
    setBusy(true); setError('');
    try { await api('/me/devices/' + encodeURIComponent(String(id)), undefined, token, 'DELETE'); await refreshDevices(token); setNotice('선택한 PSP 세션을 폐기했습니다.'); }
    catch (e) { setError(e instanceof Error ? e.message : '세션 폐기에 실패했습니다.'); }
    finally { setBusy(false); }
  }
  const terminalStatus = request && request.status !== 'pending' ? request.status : request && !left ? 'expired' : null;
  return <div className="page">
    <header><a href="/" className="brand" aria-label="Animori 홈"><img src="/logo.svg" alt=""/><span>animori<span className="brand-dot">.</span></span><b>PSP EDITION</b></a><span className="secure"><ShieldCheck size={15}/> 안전한 기기 연결</span></header>
    <main>
      <section className="story">
        <div className="eyebrow"><span/>YOUR LITTLE ANIME WORLD</div>
        <h1>작은 화면으로,<br/>더 넓은 <em>이야기.</em></h1>
        <p className="intro">당신의 PSP와 애니메이션 세계를 연결하세요.<br/>비밀번호는 이 화면에서만, 연결은 당신의 승인으로.</p>
        <div className="device-art" aria-hidden="true"><div className="orbit orbit-one"/><div className="orbit orbit-two"/><div className="handheld"><div className="dpad">✚</div><div className="psp-screen"><span>ANIMORI</span><div className="mini-cover cover-one"/><div className="mini-cover cover-two"/><div className="mini-cover cover-three"/><small>이야기가 시작되는 곳</small></div><div className="buttons"><i/><i/><i/><i/></div></div><div className="link-badge"><Link2 size={18}/></div><div className="phone"><Smartphone size={42}/><Check size={15}/></div><span className="art-caption">PLAYSTATION PORTABLE · 480 × 272</span></div>
        <div className="steps"><div><b>01</b><span>PSP에서 QR 표시</span></div><ChevronRight size={14}/><div><b>02</b><span>휴대폰으로 스캔</span></div><ChevronRight size={14}/><div className="active"><b>03</b><span>로그인 & 연결 승인</span></div></div>
        <div className="disclaimer"><ShieldCheck size={18}/><p>독립적인 홈브루 프로젝트입니다.<br/><span>라프텔 공식 서비스 또는 공식 계정 연동이 아닙니다.</span></p></div>
      </section>
      <section className="connection">
        <div className="card">
          <div className="card-heading"><div className="icon-box"><Gamepad2 size={23}/></div><span className="label">DEVICE LINK</span></div>
          <h2>{terminalStatus === 'approved' || terminalStatus === 'consumed' ? '연결 준비가 끝났어요' : user ? 'PSP 연결을 승인해 주세요' : '당신의 PSP를 연결하세요'}</h2>
          <p className="card-sub">{user ? `${user.email} 계정으로 연결합니다.` : 'Animori 계정으로 로그인한 후 연결을 승인해 주세요.'}</p>
          {approvalToken && token && !request && !error && <p className="loading"><LoaderCircle className="spin" size={16}/> 기기 요청 확인 중</p>}
          {!approvalToken && <div className="info"><Smartphone size={20}/><div><strong>PSP에서 QR 코드를 스캔해 주세요</strong><p>설정 → QR 로그인에서 연결을 시작할 수 있어요.<br/>이미 계정이 있다면 아래에서 로그인할 수 있습니다.</p></div></div>}
          {request && <div className="request-row"><div><span>연결할 기기</span><strong>PSP-3000 <b>{request.code}</b></strong></div><span className={'timer ' + (left < 30 ? 'urgent' : '')}><Timer size={14}/>{Math.floor(left / 60)}:{String(left % 60).padStart(2, '0')}</span></div>}
          {terminalStatus && <div className={'result ' + (['approved', 'consumed'].includes(terminalStatus) ? 'success' : '')}><CheckCircle2 size={26}/><h3>{statusLabels[terminalStatus] || '요청이 종료되었습니다'}</h3><p>{['approved', 'consumed'].includes(terminalStatus) ? 'PSP 화면에서 연결 결과를 확인하세요.' : 'PSP에서 새 QR 코드를 발급받고 다시 스캔해 주세요.'}</p></div>}
          {!user && <form onSubmit={authenticate}>
            <div className="form-title"><strong>{register ? '새 계정 만들기' : '계정 로그인'}</strong><button type="button" className="text-button" onClick={() => { setRegister(!register); setError(''); }}>{register ? '로그인하기' : '회원가입'}</button></div>
            <label htmlFor="email">이메일</label><input id="email" name="email" type="email" autoComplete="email" placeholder="you@example.com" required maxLength={254} value={email} onChange={e => setEmail(e.target.value)}/>
            <label htmlFor="password">비밀번호</label><input id="password" name="password" type="password" autoComplete={register ? 'new-password' : 'current-password'} placeholder={register ? '12자 이상, 128자 이하' : '비밀번호를 입력하세요'} required minLength={register ? 12 : 1} maxLength={128} value={password} onChange={e => setPassword(e.target.value)}/>
            <button className="primary" disabled={busy}>{busy ? <LoaderCircle size={18} className="spin"/> : <>{register ? '계정 만들기' : '로그인'}<ArrowRight size={18}/></>}</button>
          </form>}
          {user && pending && <div className="approve-form"><label htmlFor="code">PSP 화면의 기기 코드 입력</label><input id="code" autoComplete="off" placeholder="PSP 화면에서 코드를 확인하세요" maxLength={16} value={code} onChange={e => setCode(e.target.value.toUpperCase())}/><label className="checkbox"><input type="checkbox" checked={confirmed} onChange={e => setConfirmed(e.target.checked)}/><span>내 PSP가 맞으며, 보관함과 시청 기록에<br/>접근하도록 허용합니다.</span></label><button className="primary" disabled={busy || !confirmed || !code.trim()} onClick={() => decide(true)}><Link2 size={17}/>PSP 연결 승인<ArrowRight size={18}/></button><button className="secondary" disabled={busy || !code.trim()} onClick={() => decide(false)}><X size={15}/> 연결 거절</button></div>}
          {error && <p className="error" role="alert">{error}</p>}{notice && <p className="notice" role="status">{notice}</p>}
          {user && <div className="account-bar"><span>로그인됨</span><button className="text-button" disabled={busy} onClick={logout}><LogOut size={13}/>로그아웃</button></div>}
          <div className="privacy"><ShieldCheck size={14}/><span>일회용 QR · 150초 유효 · 명시적 승인<br/>PSP에는 계정 비밀번호가 저장되지 않습니다.</span></div>
        </div>
        {user && <section className="devices"><div><h3>연결된 PSP</h3><button className="text-button" onClick={() => refreshDevices(token).catch(e => setError(String(e)))}>새로고침</button></div>{devices?.length ? devices.map(d => <div className="device-row" key={d.id}><Gamepad2 size={18}/><span>{d.label || 'PSP-3000'}<small>세션 #{String(d.id).slice(0, 8)}</small></span><button disabled={busy} onClick={() => revoke(d.id)}>세션 폐기</button></div>) : <p>아직 연결된 PSP가 없습니다.</p>}</section>}
        <p className="card-foot">계정 로그인만으로 PSP가 연결되지는 않습니다.</p>
      </section>
    </main>
    <footer><span>ANIMORI PROJECT <i>/</i> INDEPENDENT HOMEBREW</span><span>실험용 카탈로그 · 합법적인 테스트 미디어만 사용</span></footer>
  </div>;
}
createRoot(document.getElementById('root')!).render(<App/>);
