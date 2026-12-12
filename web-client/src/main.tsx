import React, { useEffect, useMemo, useState } from 'react';
import { createRoot } from 'react-dom/client';
import { ArrowLeft, ArrowRight, Bookmark, BookmarkCheck, Check, ChevronDown, Compass, ExternalLink, Globe2, History, Home, LockKeyhole, Palette, Search, Settings2, ShieldCheck, Sun, Moon, X } from 'lucide-react';
import { isAllowedHttpsUrl, mapDestination, providerById, providers, type ProviderId } from './browserCore';
import './style.css';

type Visit = { url: string; provider: ProviderId; title: string; visitedAt: number };
type ThemeName = 'midnight' | 'paper' | 'plum' | 'ocean';
const THEME_KEY = 'animori-theme-v1';
const HISTORY_KEY = 'animori-history-v1';
const BOOKMARK_KEY = 'animori-bookmarks-v1';
const themes: { id: ThemeName; label: string; color: string; mode: 'dark' | 'light' }[] = [
  { id: 'midnight', label: '미드나잇', color: '#a991ff', mode: 'dark' },
  { id: 'paper', label: '페이퍼', color: '#8c63e8', mode: 'light' },
  { id: 'plum', label: '플럼', color: '#ee83bb', mode: 'dark' },
  { id: 'ocean', label: '오션', color: '#67c7d4', mode: 'dark' },
];
function loadJson<T>(key: string, fallback: T): T {
  try { const value = localStorage.getItem(key); return value ? JSON.parse(value) as T : fallback; } catch { return fallback; }
}

export function App() {
  const [theme, setTheme] = useState<ThemeName>(() => loadJson(THEME_KEY, 'midnight'));
  const [activeProvider, setActiveProvider] = useState<ProviderId>('laftel');
  const [address, setAddress] = useState('');
  const [query, setQuery] = useState('');
  const [current, setCurrent] = useState<Visit | null>(null);
  const [visits, setVisits] = useState<Visit[]>(() => loadJson(HISTORY_KEY, []));
  const [bookmarks, setBookmarks] = useState<Visit[]>(() => loadJson(BOOKMARK_KEY, []));
  const [historyIndex, setHistoryIndex] = useState(-1);
  const [message, setMessage] = useState('');
  const [showSettings, setShowSettings] = useState(false);
  const [showHistory, setShowHistory] = useState(false);
  const [showBookmarks, setShowBookmarks] = useState(false);
  const [frameKey, setFrameKey] = useState(0);
  const selectedTheme = useMemo(() => themes.find((item) => item.id === theme) ?? themes[0], [theme]);

  useEffect(() => { localStorage.setItem(THEME_KEY, JSON.stringify(theme)); }, [theme]);
  useEffect(() => { localStorage.setItem(HISTORY_KEY, JSON.stringify(visits.slice(0, 30))); }, [visits]);
  useEffect(() => { localStorage.setItem(BOOKMARK_KEY, JSON.stringify(bookmarks)); }, [bookmarks]);
  useEffect(() => { document.documentElement.dataset.mode = selectedTheme.mode; document.documentElement.style.setProperty('--accent', selectedTheme.color); }, [selectedTheme]);

  function visit(url: string, providerId: ProviderId, record = true) {
    const verified = isAllowedHttpsUrl(url);
    if (!verified.url || !verified.provider) { setMessage(verified.error ?? '안전하지 않은 주소입니다.'); return; }
    const item: Visit = { url: verified.url.toString(), provider: verified.provider.id, title: verified.provider.name, visitedAt: Date.now() };
    setActiveProvider(item.provider);
    setAddress(item.url);
    setCurrent(item);
    setShowHistory(false);
    setShowBookmarks(false);
    setMessage('');
    setFrameKey((key) => key + 1);
    if (record) {
      setVisits((old) => [item, ...old.filter((entry) => entry.url !== item.url)].slice(0, 30));
      setHistoryIndex(-1);
    }
  }

  function go(input = address) {
    const result = mapDestination(input, activeProvider);
    if (!result.ok) { setMessage(result.error); return; }
    visit(result.url, result.provider.id);
  }

  function goBack() {
    const next = historyIndex < 0 ? 1 : historyIndex + 1;
    const item = visits[next];
    if (!item) return;
    setHistoryIndex(next);
    visit(item.url, item.provider, false);
  }
  function goForward() {
    if (historyIndex <= 0) { setCurrent(null); setHistoryIndex(-1); return; }
    const next = historyIndex - 1;
    const item = visits[next];
    if (item) { setHistoryIndex(next); visit(item.url, item.provider, false); }
  }
  function toggleBookmark(item: Visit) {
    const exists = bookmarks.some((saved) => saved.url === item.url);
    setBookmarks((old) => exists ? old.filter((saved) => saved.url !== item.url) : [item, ...old]);
  }
  function openProviderSearch(providerId: ProviderId, searchTerm = '') {
    setActiveProvider(providerId);
    if (searchTerm) {
      const result = mapDestination(searchTerm, providerId);
      if (result.ok) visit(result.url, result.provider.id);
    } else {
      const provider = providerById(providerId);
      visit(provider.home, provider.id);
    }
  }

  const isBookmarked = !!current && bookmarks.some((item) => item.url === current.url);
  const themeLabel = selectedTheme.label;

  return <div className="app-shell">
    <aside className="sidebar">
      <button className="brand" onClick={() => { setCurrent(null); setShowHistory(false); setShowBookmarks(false); }} aria-label="Animori 홈"><span className="brand-mark">a<span>.</span></span><span><b>animori</b><small>ANIME BROWSER</small></span></button>
      <div className="side-label">BROWSER</div>
      <nav aria-label="주요 메뉴">
        <button className={!showHistory && !showBookmarks ? 'nav-item active' : 'nav-item'} onClick={() => { setCurrent(null); setShowHistory(false); setShowBookmarks(false); }}><Home size={18}/> 홈 <kbd>⌘1</kbd></button>
        <button className={showBookmarks ? 'nav-item active' : 'nav-item'} onClick={() => { setCurrent(null); setShowHistory(false); setShowBookmarks(true); }}><Bookmark size={18}/> 북마크</button>
        <button className={showHistory ? 'nav-item active' : 'nav-item'} onClick={() => { setCurrent(null); setShowBookmarks(false); setShowHistory(true); }}><History size={18}/> 방문 기록</button>
      </nav>
      <div className="side-label services-label">STREAMING MAP</div>
      <div className="service-nav">{providers.map((provider) => <button key={provider.id} className="service-link" onClick={() => openProviderSearch(provider.id)}><span className={`service-mark ${provider.id}`}>{provider.mark}</span><span>{provider.name}</span><ExternalLink size={13}/></button>)}</div>
      <div className="side-bottom"><div className="core-badge"><span className="pulse-dot"/><div><b>Animori Core</b><small>HTTPS · 서비스 허용 목록</small></div></div><button className="settings-link" onClick={() => setShowSettings(true)}><Settings2 size={17}/> 테마 및 설정</button></div>
    </aside>

    <main className="main-area">
      <header className="topbar">
        <div className="browser-controls">
          <button className="icon-button" onClick={goBack} disabled={!visits.length} aria-label="뒤로"><ArrowLeft size={17}/></button>
          <button className="icon-button" onClick={goForward} disabled={!current} aria-label="앞으로"><ArrowRight size={17}/></button>
          <button className="icon-button home-control" onClick={() => { setCurrent(null); setShowHistory(false); setShowBookmarks(false); }} aria-label="홈"><Home size={16}/></button>
        </div>
        <form className="address-bar" onSubmit={(event) => { event.preventDefault(); go(); }}>
          <LockKeyhole size={15} className="address-lock"/><input aria-label="HTTPS 주소 또는 애니 검색어" placeholder="서비스 주소 또는 애니메이션 검색" value={address} onChange={(event) => setAddress(event.target.value)}/><button className="address-submit" aria-label="이동"><ArrowRight size={17}/></button>
        </form>
        <div className="top-actions"><span className="secure-label"><ShieldCheck size={15}/> 보호 중</span><button className="icon-button theme-trigger" onClick={() => setShowSettings(true)} aria-label="테마 설정"><Palette size={17}/></button></div>
      </header>

      {message && <div className="notice-bar" role="alert"><ShieldCheck size={16}/>{message}<button onClick={() => setMessage('')} aria-label="알림 닫기"><X size={15}/></button></div>}

      {showHistory ? <section className="content-page"><div className="section-eyebrow"><History size={15}/> YOUR ROUTE HISTORY</div><h1>방문 기록</h1><p className="section-desc">이 기기에만 저장된 최근 서비스 방문입니다.</p>{visits.length ? <div className="history-list">{visits.map((item) => <button className="history-row" key={`${item.url}-${item.visitedAt}`} onClick={() => visit(item.url, item.provider)}><span className={`service-mark ${item.provider}`}>{providerById(item.provider).mark}</span><span className="history-info"><b>{item.title}</b><small>{item.url}</small></span><time>{new Date(item.visitedAt).toLocaleDateString()}</time><ArrowRight size={16}/></button>)}</div> : <EmptyState title="아직 기록이 없어요" text="스트리밍 서비스를 열면 이곳에 표시됩니다."/>}</section>
      : showBookmarks ? <section className="content-page"><div className="section-eyebrow"><Bookmark size={15}/> SAVED FOR LATER</div><h1>북마크</h1><p className="section-desc">즐겨 찾는 스트리밍 주소를 이 기기에 저장합니다.</p>{bookmarks.length ? <div className="history-list">{bookmarks.map((item) => <div className="history-row" key={item.url}><button className="bookmark-open" onClick={() => visit(item.url, item.provider)}><span className={`service-mark ${item.provider}`}>{providerById(item.provider).mark}</span><span className="history-info"><b>{item.title}</b><small>{item.url}</small></span></button><button className="icon-button remove-bookmark" onClick={() => toggleBookmark(item)} aria-label="북마크 삭제"><X size={16}/></button></div>)}</div> : <EmptyState title="저장된 북마크가 없습니다" text="서비스를 연 뒤 주소창 옆 북마크 아이콘을 눌러 저장하세요."/>}</section>
      : current ? <section className="browser-view"><div className="tab-row"><div className="browser-tab"><span className={`service-mark tiny ${current.provider}`}>{providerById(current.provider).mark}</span><span>{current.title}</span><button onClick={() => setCurrent(null)} aria-label="탭 닫기"><X size={14}/></button></div><button className="new-tab" onClick={() => setCurrent(null)} aria-label="새 탭"><span>+</span></button><div className="tab-security"><LockKeyhole size={13}/> HTTPS 연결</div></div><div className="web-frame-wrap"><iframe key={frameKey} className="web-frame" src={current.url} title={`${current.title} 애니메이션 서비스`} referrerPolicy="no-referrer" sandbox="allow-forms allow-scripts allow-same-origin allow-popups allow-popups-to-escape-sandbox allow-presentation"/><div className="frame-fallback"><div className="fallback-icon"><Globe2 size={30}/></div><span className="section-eyebrow">SECURE PROVIDER HANDOFF</span><h2>{current.title}에서 이어보기</h2><p>서비스 사이트가 브라우저 내 표시를 허용하지 않으면 공식 사이트를 새 탭에서 열어 주세요. 로그인·재생은 해당 서비스에서 직접 처리됩니다.</p><a className="primary-button" href={current.url} target="_blank" rel="noopener noreferrer">공식 서비스 열기 <ExternalLink size={16}/></a><button className="bookmark-action" onClick={() => toggleBookmark(current)}>{isBookmarked ? <BookmarkCheck size={16}/> : <Bookmark size={16}/>} {isBookmarked ? '북마크 저장됨' : '이 주소 북마크'}</button></div></div></section>
      : <section className="home-view">
        <div className="hero"><div className="hero-glow"/><div className="hero-copy"><div className="section-eyebrow"><span className="eyebrow-dot"/> YOUR ANIME, YOUR WAY</div><h1>다음 이야기는<br/><em>어디에서</em> 볼까요?</h1><p>즐겨 찾는 애니메이션 스트리밍 서비스로<br/>안전하게 이동하세요.</p><form className="hero-search" onSubmit={(event) => { event.preventDefault(); go(query); }}><Search size={18}/><input aria-label="애니메이션 검색" placeholder="작품명이나 서비스 주소를 입력" value={query} onChange={(event) => setQuery(event.target.value)}/><button type="button" className="provider-select" onClick={() => setActiveProvider(providers[(providers.findIndex((item) => item.id === activeProvider) + 1) % providers.length].id)} title="검색 서비스 변경"><span className={`service-mark tiny ${activeProvider}`}>{providerById(activeProvider).mark}</span><span>{providerById(activeProvider).name}</span><ChevronDown size={14}/></button><button className="search-go" aria-label="검색"><ArrowRight size={18}/></button></form><div className="search-hint"><LockKeyhole size={12}/> 검색어는 선택한 공식 서비스로 전달됩니다.</div></div><div className="hero-art" aria-hidden="true"><div className="art-orbit orbit-a"/><div className="art-orbit orbit-b"/><div className="poster poster-back"><span>ANIME<br/>ARCHIVE</span></div><div className="poster poster-front"><div className="poster-sun"/><div className="poster-mountain"/><div className="poster-label">A NEW STORY<br/><b>STARTS HERE</b></div></div><div className="spark spark-one">✦</div><div className="spark spark-two">✧</div></div></div>
        <div className="section-heading"><div><div className="section-eyebrow">MAPPED STREAMING SERVICES</div><h2>서비스 바로가기</h2></div><span className="mapping-count"><span/> {providers.length}개 등록</span></div>
        <div className="provider-grid">{providers.map((provider, index) => <button className="provider-card" key={provider.id} onClick={() => openProviderSearch(provider.id)} style={{ animationDelay: `${index * 70}ms` }}><div className={`provider-logo ${provider.id}`}>{provider.mark}</div><div className="provider-copy"><b>{provider.name}</b><span>{provider.description}</span></div><div className="provider-arrow"><ArrowRight size={16}/></div></button>)}</div>
        <div className="safety-strip"><div className="safety-icon"><ShieldCheck size={18}/></div><div><b>HTTPS · 등록 서비스만 연결</b><span>Animori Core가 주소와 허용 도메인을 확인합니다. 계정·재생 데이터는 이 앱에서 수집하지 않습니다.</span></div><button onClick={() => setShowSettings(true)}>설정 <ArrowRight size={14}/></button></div>
      </section>}
      <footer className="app-footer"><span><b>ANIMORI CORE</b> <i>·</i> HTTPS ONLY</span><span>서비스 로그인과 콘텐츠 이용은 각 공식 서비스 정책을 따릅니다.</span></footer>
    </main>

    {showSettings && <div className="overlay" role="presentation" onClick={(event) => { if (event.target === event.currentTarget) setShowSettings(false); }}><section className="settings-panel" role="dialog" aria-modal="true" aria-labelledby="settings-title"><div className="settings-head"><div><div className="section-eyebrow"><Palette size={14}/> PERSONALIZE</div><h2 id="settings-title">테마 설정</h2></div><button className="icon-button" onClick={() => setShowSettings(false)} aria-label="닫기"><X size={18}/></button></div><p>선호하는 색상과 밝기를 선택하세요. 설정은 이 기기에 저장됩니다.</p><div className="theme-grid">{themes.map((item) => <button key={item.id} className={`theme-card ${theme === item.id ? 'selected' : ''}`} onClick={() => setTheme(item.id)}><span className={`theme-preview ${item.id}`}><i/><i/><i/></span><span>{item.label}</span>{theme === item.id && <Check size={15}/>}</button>)}</div><div className="setting-row"><div className="setting-icon">{selectedTheme.mode === 'dark' ? <Moon size={17}/> : <Sun size={17}/>}</div><div><b>모양</b><span>{selectedTheme.mode === 'dark' ? '다크 모드' : '라이트 모드'}</span></div><span className="setting-current">{themeLabel}</span></div><div className="settings-note"><ShieldCheck size={16}/><span>Animori Core는 HTTPS 주소만 허용하고 등록된 애니메이션 스트리밍 도메인 밖으로 이동하지 않습니다.</span></div><button className="done-button" onClick={() => setShowSettings(false)}>완료</button></section></div>}
  </div>;
}
function EmptyState({ title, text }: { title: string; text: string }) { return <div className="empty-state"><div><Compass size={25}/></div><b>{title}</b><span>{text}</span></div>; }
createRoot(document.getElementById('root')!).render(<App/>);
