'use client';

import { useState } from 'react';
import { apiFetch, setToken } from '@/lib/admin-client';
import { Modal } from './Modal';

/**
 * Admin login from the landing header: verifies the token against the real
 * API, shows the live totals, then opens the full dashboard at /admin.
 */
export default function AdminRedirectModal({ open, onClose, onDone }) {
  const [token, setInput] = useState('');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [stats, setStats] = useState(null);

  async function login(e) {
    e.preventDefault();
    const value = token.trim();
    if (!value) {
      setError('ADMIN_TOKEN wajib diisi');
      return;
    }
    setBusy(true);
    setError('');
    try {
      const body = await apiFetch('/stats?recent=3', { token: value });
      setToken(value);
      setStats(body.data);
      onDone();
    } catch (err) {
      setError(err.message);
    } finally {
      setBusy(false);
    }
  }

  return (
    <Modal open={open} onClose={onClose} kicker="noir.wtf · internal" title="noir · license admin" maxWidth="32rem">
      {stats ? (
        <div className="space-y-4">
          <div className="grid grid-cols-3 gap-2.5 text-center">
            <Stat label="Active keys" value={stats.keys.active} />
            <Stat label="Qris today" value={rupiahShort(stats.orders_today.revenue_idr)} tone="emerald" />
            <Stat label="Trial" value={stats.trials_today} tone="violet" />
          </div>
          <p className="text-xs text-emerald-400">Token valid — membuka dashboard…</p>
        </div>
      ) : (
        <form className="space-y-4" onSubmit={login}>
          <p className="text-xs text-zinc-400">
            Admin endpoints are protected by{' '}
            <code className="text-zinc-200 bg-white/5 px-1.5 py-0.5 rounded">ADMIN_TOKEN</code>. Masukkan
            token bearer untuk membuka dashboard.
          </p>
          <div>
            <label className="field-label" htmlFor="admin-token">Admin token</label>
            <input
              id="admin-token"
              type="password"
              className="key-input normal-case"
              placeholder="••••••••••••••••••••••••"
              autoComplete="current-password"
              value={token}
              onChange={(e) => setInput(e.target.value)}
            />
          </div>
          {error && <p className="text-xs text-rose-400">{error}</p>}
          <div className="flex items-center justify-end">
            <button type="submit" className="btn-light" disabled={busy}>
              {busy ? 'Memeriksa…' : 'Masuk Panel'}
            </button>
          </div>
        </form>
      )}
    </Modal>
  );
}

function Stat({ label, value, tone }) {
  const cls = tone === 'emerald' ? 'stat-emerald' : tone === 'violet' ? 'stat-violet' : 'stat-plain';
  return (
    <div className="stat">
      <div className="text-[11px] font-mono uppercase text-zinc-500">{label}</div>
      <div className={`text-lg font-bold font-mono mt-0.5 ${cls}`}>{value}</div>
    </div>
  );
}

function rupiahShort(n) {
  const v = Number(n || 0);
  if (v >= 1_000_000) return `Rp ${(v / 1_000_000).toFixed(1)}jt`;
  if (v >= 1000) return `Rp ${Math.round(v / 1000)}k`;
  return `Rp ${v}`;
}
