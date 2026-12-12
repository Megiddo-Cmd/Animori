export type ProviderId = 'laftel' | 'crunchyroll' | 'netflix' | 'disney' | 'primevideo';

export type StreamingProvider = {
  id: ProviderId;
  name: string;
  hostname: string;
  home: string;
  searchPath: string;
  queryParam: string;
  description: string;
  mark: string;
};

export const providers: StreamingProvider[] = [
  { id: 'laftel', name: '라프텔', hostname: 'laftel.net', home: 'https://laftel.net/', searchPath: '/search', queryParam: 'keyword', description: '한국 애니메이션 스트리밍', mark: 'L' },
  { id: 'crunchyroll', name: 'Crunchyroll', hostname: 'crunchyroll.com', home: 'https://www.crunchyroll.com/', searchPath: '/search', queryParam: 'q', description: '애니메이션 스트리밍', mark: 'CR' },
  { id: 'netflix', name: 'Netflix', hostname: 'netflix.com', home: 'https://www.netflix.com/', searchPath: '/search', queryParam: 'q', description: '애니메이션 컬렉션', mark: 'N' },
  { id: 'disney', name: 'Disney+', hostname: 'disneyplus.com', home: 'https://www.disneyplus.com/', searchPath: '/search', queryParam: 'q', description: '애니메이션과 오리지널 작품', mark: 'D+' },
  { id: 'primevideo', name: 'Prime Video', hostname: 'primevideo.com', home: 'https://www.primevideo.com/', searchPath: '/search', queryParam: 'phrase', description: '애니메이션 스트리밍', mark: '▶' },
];

export type NavigationResult =
  | { ok: true; url: string; provider: StreamingProvider }
  | { ok: false; error: string };

export function providerById(id: ProviderId): StreamingProvider {
  return providers.find((provider) => provider.id === id) ?? providers[0];
}

export function isAllowedHttpsUrl(raw: string): { url?: URL; provider?: StreamingProvider; error?: string } {
  let url: URL;
  try {
    url = new URL(raw);
  } catch {
    return { error: '주소 형식을 확인해 주세요.' };
  }
  if (url.protocol !== 'https:') return { error: '보안 연결을 위해 HTTPS 주소만 열 수 있습니다.' };
  if (url.username || url.password) return { error: '계정 정보가 포함된 주소는 열 수 없습니다.' };
  const hostname = url.hostname.toLowerCase().replace(/\.$/, '');
  const provider = providers.find((item) => hostname === item.hostname || hostname.endsWith(`.${item.hostname}`));
  if (!provider) return { error: '등록된 애니메이션 스트리밍 서비스 주소만 열 수 있습니다.' };
  return { url, provider };
}

export function mapDestination(input: string, selectedProvider: ProviderId = 'laftel'): NavigationResult {
  const value = input.trim();
  if (!value) return { ok: false, error: '서비스 이름, 검색어 또는 HTTPS 주소를 입력해 주세요.' };

  const selected = providerById(selectedProvider);
  const normalizeAlias = (text: string) => text.toLocaleLowerCase().replace(/[^a-z0-9가-힣]/g, '');
  const normalizedInput = normalizeAlias(value);
  const alias = providers.find((provider) => normalizedInput === normalizeAlias(provider.name) || normalizedInput === normalizeAlias(provider.id));
  if (alias) return { ok: true, url: alias.home, provider: alias };

  if (/^https?:\/\//i.test(value) || (!/\s/.test(value) && value.includes('.'))) {
    const candidate = /^https?:\/\//i.test(value) ? value : `https://${value}`;
    const validated = isAllowedHttpsUrl(candidate);
    if (!validated.url || !validated.provider) return { ok: false, error: validated.error ?? '주소를 열 수 없습니다.' };
    return { ok: true, url: validated.url.toString(), provider: validated.provider };
  }

  const search = new URL(selected.searchPath, selected.home);
  search.searchParams.set(selected.queryParam, value);
  return { ok: true, url: search.toString(), provider: selected };
}
