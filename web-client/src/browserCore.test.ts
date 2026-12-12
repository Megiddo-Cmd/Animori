import { describe, expect, it } from 'vitest';
import { isAllowedHttpsUrl, mapDestination } from './browserCore';

describe('Animori Core HTTPS service mapping', () => {
  it('maps a provider alias to its official HTTPS home', () => {
    expect(mapDestination('Crunchyroll')).toMatchObject({ ok: true, url: 'https://www.crunchyroll.com/' });
  });

  it('routes title searches only through the selected service', () => {
    const result = mapDestination('스파이 패밀리', 'netflix');
    expect(result.ok).toBe(true);
    if (result.ok) {
      const url = new URL(result.url);
      expect(url.hostname).toBe('www.netflix.com');
      expect(url.searchParams.get('q')).toBe('스파이 패밀리');
    }
  });

  it('accepts HTTPS addresses on an approved streaming provider', () => {
    expect(isAllowedHttpsUrl('https://www.netflix.com/browse').provider?.id).toBe('netflix');
  });

  it('rejects plaintext HTTP even when the domain is approved', () => {
    const result = mapDestination('http://laftel.net');
    expect(result).toMatchObject({ ok: false, error: '보안 연결을 위해 HTTPS 주소만 열 수 있습니다.' });
  });

  it('rejects arbitrary and lookalike domains', () => {
    expect(isAllowedHttpsUrl('https://example.com')).toMatchObject({ error: '등록된 애니메이션 스트리밍 서비스 주소만 열 수 있습니다.' });
    expect(isAllowedHttpsUrl('https://laftel.net.evil.example')).toMatchObject({ error: '등록된 애니메이션 스트리밍 서비스 주소만 열 수 있습니다.' });
  });

  it('rejects credentials embedded in an otherwise approved URL', () => {
    expect(isAllowedHttpsUrl('https://user:pass@laftel.net')).toMatchObject({ error: '계정 정보가 포함된 주소는 열 수 없습니다.' });
  });
});
