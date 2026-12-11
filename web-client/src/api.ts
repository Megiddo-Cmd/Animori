export type User = { id: string; email: string };
export type DeviceRequest = { id: string; code: string; status: string; expires_at: number | string };
export const statusLabels: Record<string, string> = { pending: '연결 승인 대기 중', approved: 'PSP 연결이 승인되었습니다', consumed: '이미 연결된 요청입니다', expired: '요청 시간이 만료되었습니다', cancelled: 'PSP에서 연결을 취소했습니다', rejected: '연결 요청을 거절했습니다' };
const apiBase = (import.meta.env.VITE_API_BASE_URL || '').trim().replace(/\/+$/, '');
export function apiEndpoint(path: string): string {
  return `${apiBase}/api/v1${path.startsWith('/') ? path : `/${path}`}`;
}
export function secondsLeft(expires: number | string, now = Date.now()): number {
  const end = typeof expires === 'number' ? expires * 1000 : new Date(expires).getTime();
  return Number.isFinite(end) ? Math.max(0, Math.ceil((end - now) / 1000)) : 0;
}
export async function api<T>(path: string, body?: unknown, token?: string, method?: string): Promise<T> {
  const response = await fetch(apiEndpoint(path), { method: method || (body === undefined ? 'GET' : 'POST'), headers: { 'Content-Type': 'application/json', ...(token ? { Authorization: 'Bearer ' + token } : {}) }, ...(body === undefined ? {} : { body: JSON.stringify(body) }), cache: 'no-store', credentials: 'omit' });
  const data = await response.json().catch(() => ({}));
  if (!response.ok) {
    const detail = typeof data.detail === 'string' ? data.detail : '입력 정보를 확인해 주세요.';
    throw new Error(response.status === 401 ? '로그인이 필요하거나 세션이 만료되었습니다.' : response.status === 429 ? '요청이 많습니다. 잠시 후 다시 시도해 주세요.' : detail);
  }
  return data as T;
}
