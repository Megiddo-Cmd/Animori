// @vitest-environment jsdom
import React from 'react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { secondsLeft, statusLabels, api } from './api';
vi.mock('react-dom/client', () => ({ createRoot: () => ({ render: () => {} }) }));
import { App } from './main';
afterEach(() => { cleanup(); vi.restoreAllMocks(); });
describe('device authentication', () => {
  it('expires without a negative countdown', () => { expect(secondsLeft(150, 151000)).toBe(0); expect(secondsLeft(150, 140000)).toBe(10); expect(secondsLeft('invalid')).toBe(0); });
  it('distinguishes all terminal states', () => { const values = ['approved','consumed','expired','cancelled','rejected'].map(s => statusLabels[s]); expect(new Set(values).size).toBe(5); });
  it('does not approve when simply opening the page', () => { const fetch = vi.spyOn(globalThis, 'fetch'); window.history.replaceState({}, '', '/'); render(<App/>); expect(screen.getByText('PSP에서 QR 코드를 스캔해 주세요')).toBeTruthy(); expect(fetch).not.toHaveBeenCalled(); expect(screen.queryByText('PSP 연결 승인')).toBeNull(); });
  it('offers real registration form with password constraints', () => { render(<App/>); fireEvent.click(screen.getByRole('button', {name:'회원가입'})); expect(screen.getByLabelText('비밀번호').getAttribute('minlength')).toBe('12'); expect(screen.getByRole('button',{name:'계정 만들기'})).toBeTruthy(); });
  it('sends bearer only when supplied and fails closed on auth errors', async () => { vi.spyOn(globalThis,'fetch').mockResolvedValue(new Response(JSON.stringify({detail:'Unauthorized'}),{status:401,headers:{'Content-Type':'application/json'}})); await expect(api('/me',undefined,'test-session')).rejects.toThrow('로그인이 필요'); expect(fetch).toHaveBeenCalledWith('/api/v1/me',expect.objectContaining({credentials:'omit',headers:expect.objectContaining({Authorization:'Bearer test-session'})})); });
});
