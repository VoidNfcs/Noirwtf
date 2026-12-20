'use client';

// Same contract as the old admin.html: token goes in `x-admin-token`,
// sessionStorage keeps it across reloads within the tab.
export const TOKEN_KEY = 'noir_admin_token';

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
  const authToken = token ?? storedToken();

  const res = await fetch('/api/v1/admin' + path, {
    method,
    headers: {
      'content-type': 'application/json',
      'x-admin-token': authToken,
    },
    body: body === undefined ? undefined : JSON.stringify(body),
  });

  let payload = {};
  try {
    payload = await res.json();
  } catch {
    // empty / non-json response
  }

  if (res.status === 401 || res.status === 503) {
    setToken('');
    throw new Error(payload.message || 'Unauthorized - check ADMIN_TOKEN');
  }
  if (!res.ok || payload.success === false) {
    throw new Error(payload.message || 'HTTP ' + res.status);
  }
  return payload;
}
