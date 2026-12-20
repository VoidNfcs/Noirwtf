'use client';

import { useState } from 'react';
import { apiFetch, setToken, storedToken } from '@/lib/admin-client';

/**
 * Admin token card. Verifies the token with a real GET /admin/stats call
 * (bearer), stores it for the tab, and reports `onConnected`.
 */
export default function TokenGate({ status, statusKind, loggedIn, onConnected, onCleared, onStatus }) {
  const [token, setInput] = useState(() => storedToken());
  const [visible, setVisible] = useState(false);
  const [busy, setBusy] = useState(false);
  const [demoBusy, setDemoBusy] = useState(false);

  async function connect() {
    const value = token.trim();
    if (!value) {
      onStatus('Error: ADMIN_TOKEN tidak boleh kosong.', 'err');
      return;
    }

    setBusy(true);
    try {
      const probe = await apiFetch('/stats?recent=1', { token: value });
      setToken(value);
      const stats = probe.data || {};
      onConnected(stats.keys?.total ?? 0);
      onStatus(
        `Authenticated with Bearer token · ${stats.keys?.active ?? 0} key aktif · ${stats.orders_today?.paid ?? 0} order terbayar hari ini`,
        'ok',
      );
    } catch (err) {
      setToken('');
      onStatus(err.message, 'err');
    } finally {
      setBusy(false);
    }
  }

  async function fillSample() {
    setDemoBusy(true);
    try {
      // The sample is the real token only in local/dev servers that ship one.
      const res = await fetch('/api/v1/admin/demo-token');
      if (!res.ok) {
        onStatus('Sample token tidak tersedia di server ini — paste ADMIN_TOKEN dari server/.env', 'err');
        return;
      }
      const body = await res.json();
      setInput(body.data?.token || '');
      setVisible(true);
      onStatus('Sample ADMIN_TOKEN diisi — klik Connect', 'ok');
    } catch {
      onStatus('Sample token tidak tersedia di server ini — paste ADMIN_TOKEN dari server/.env', 'err');
    } finally {
      setDemoBusy(false);
    }
  }

  function clear() {
    setToken('');
    setInput('');
    setVisible(false);
    onCleared();
  }

  const tone =
    statusKind === 'ok' ? 'emerald' : statusKind === 'err' ? 'rose' : loggedIn ? 'emerald' : 'zinc';

  return (
    <section className="surface-card auth-card" aria-label="Admin token">
      <div className="auth-head">
        <label htmlFor="token" className="auth-label">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" aria-hidden="true">
            <rect x="3" y="11" width="18" height="11" rx="2" ry="2" />
            <path d="M7 11V7a5 5 0 0 1 10 0v4" />
          </svg>
          <span>Admin token</span>
        </label>

        <button type="button" className="demo-token" onClick={fillSample} disabled={demoBusy}>
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" aria-hidden="true">
            <path strokeLinecap="round" strokeLinejoin="round" d="M13 10V3L4 14h7v7l9-11h-7z" />
          </svg>
          <span>{demoBusy ? 'Memeriksa…' : 'Paste Sample Token'}</span>
        </button>
      </div>

      <div className="auth-row">
        <div className="auth-input-wrap">
          <input
            id="token"
            type={visible ? 'text' : 'password'}
            autoComplete="off"
            placeholder="paste ADMIN_TOKEN from server/.env"
            className="admin-input mono auth-input"
            value={token}
            onChange={(e) => setInput(e.target.value)}
            onKeyDown={(e) => {
              if (e.key === 'Enter') connect();
            }}
          />
          <button
            type="button"
            className="auth-eye"
            onClick={() => setVisible((v) => !v)}
            title="Show / Hide Token"
            aria-label={visible ? 'Sembunyikan token' : 'Tampilkan token'}
          >
            <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
              {visible ? (
                <>
                  <path strokeLinecap="round" strokeLinejoin="round" d="M3 3l18 18" />
                  <path
                    strokeLinecap="round"
                    strokeLinejoin="round"
                    d="M10.6 5.1A10.9 10.9 0 0112 5c4.5 0 8.3 2.9 9.5 7a11.4 11.4 0 01-3.1 4.3M6.3 6.8A11.3 11.3 0 002.5 12c1.3 4.1 5.1 7 9.5 7a10.7 10.7 0 004.6-1"
                  />
                </>
              ) : (
                <>
                  <path strokeLinecap="round" strokeLinejoin="round" d="M15 12a3 3 0 11-6 0 3 3 0 016 0z" />
                  <path
                    strokeLinecap="round"
                    strokeLinejoin="round"
                    d="M2.458 12C3.732 7.943 7.523 5 12 5c4.478 0 8.268 2.943 9.542 7-1.274 4.057-5.064 7-9.542 7-4.477 0-8.268-2.943-9.542-7z"
                  />
                </>
              )}
            </svg>
          </button>
        </div>

        <div className="auth-actions">
          <button type="button" className="btn-accent auth-connect" onClick={connect} disabled={busy}>
            {busy ? 'Connecting…' : loggedIn ? 'Reconnect' : 'Connect'}
          </button>
          <button type="button" className="btn-ghost" onClick={clear}>
            Clear
          </button>
          {loggedIn && (
            <span className="auth-live">
              <span className="hero-dot" />
              <span className="mono">SESSION AKTIF</span>
            </span>
          )}
        </div>
      </div>

      <div className={`auth-status tone-${tone}`} role="status">
        <span className={`auth-status-dot tone-${tone}`} />
        <span>{status}</span>
      </div>
    </section>
  );
}
