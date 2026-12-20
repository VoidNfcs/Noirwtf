'use client';

// Admin API client. The token goes in `x-admin-token`; sessionStorage keeps it
// across reloads within the tab only (closing the tab clears the session).
export const TOKEN_KEY = 'noir_admin_token';
const REQUEST_TIMEOUT_MS = 20_000;

export class ApiError extends Error {
  constructor(message, { status = 0, code = '', auth = false } = {}) {
    super(message);
    this.name = 'ApiError';
    this.status = status;
    this.code = code;
    // `auth` errors mean the stored token is no longer usable and the
    // workspace must be locked again.
    this.auth = auth;
  }
}

export function setToken(token) {
  if (typeof window === 'undefined') return;
  if (token) sessionStorage.setItem(TOKEN_KEY, token);
  else sessionStorage.removeItem(TOKEN_KEY);
}

export function storedToken() {
  if (typeof window === 'undefined') return '';
  return sessionStorage.getItem(TOKEN_KEY) || '';
}

export async function apiFetch(path, { method = 'GET', body, token } = {}) {
  // `token` is used right after a successful login probe; otherwise the
  // sessionStorage copy is the source of truth (survives page reloads).
  const authToken = String(token ?? storedToken()).trim();

  const controller = new AbortController();
  const timer = setTimeout(() => controller.abort(), REQUEST_TIMEOUT_MS);
  let res;
  try {
    res = await fetch('/api/v1/admin' + path, {
      method,
      headers: {
        'content-type': 'application/json',
        'x-admin-token': authToken,
      },
      body: body === undefined ? undefined : JSON.stringify(body),
      signal: controller.signal,
      cache: 'no-store',
    });
  } catch (err) {
    const timedOut = err?.name === 'AbortError';
    throw new ApiError(
      timedOut
        ? 'Server tidak merespons — coba lagi'
        : 'Tidak bisa terhubung ke server — periksa koneksi lalu coba lagi',
      { code: timedOut ? 'timeout' : 'network_error' },
    );
  } finally {
    clearTimeout(timer);
  }

  let payload = {};
  try {
    payload = await res.json();
  } catch {
    // empty / non-json response
  }

  if (res.status === 401 || res.status === 503) {
    setToken('');
    throw new ApiError(payload.message || 'Sesi berakhir atau token tidak valid', {
      status: res.status,
      code: payload.code || 'unauthorized',
      auth: true,
    });
  }
  if (res.status === 429) {
    const retryAfter = res.headers.get('retry-after');
    throw new ApiError(
      retryAfter
        ? `Terlalu banyak percobaan — coba lagi dalam ${retryAfter} detik`
        : payload.message || 'Terlalu banyak percobaan — coba lagi nanti',
      { status: 429, code: payload.code || 'rate_limited' },
    );
  }
  if (!res.ok || payload.success === false) {
    throw new ApiError(payload.message || 'HTTP ' + res.status, {
      status: res.status,
      code: payload.code || '',
    });
  }
  return payload;
}
