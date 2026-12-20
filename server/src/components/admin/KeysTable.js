'use client';

import CopyIconButton from './CopyIconButton';
import StatusBadge from './StatusBadge';
import { countdown, keyState, planText } from '@/lib/stats-client';

/**
 * Keys data table. On phones each row becomes a stacked card (CSS + the
 * `data-label` attributes), on tablets/desktops it stays a classic table.
 * `now` is passed from the page so the countdowns share one clock per update.
 */
export default function KeysTable({
  rows,
  onAction,
  onCopy,
  canExtend,
  now,
  busyKey = '',
  loading = false,
  hasFilter = false,
  searchQuery = '',
}) {
  if (loading && rows.length === 0) {
    return (
      <div className="surface-card keys-panel">
        <div className="admin-loading" role="status" aria-live="polite">
          <span className="admin-loading-spinner" aria-hidden="true" />
          <span>Memuat keys…</span>
        </div>
      </div>
    );
  }

  if (rows.length === 0) {
    const narrowed = hasFilter || Boolean(searchQuery);
    return (
      <div className="surface-card keys-panel">
        <div className="table-empty">
          <div className="table-empty-title">
            {narrowed ? 'Tidak ada serial key ditemukan' : 'Belum ada serial key'}
          </div>
          <p className="table-empty-copy">
            {narrowed
              ? 'Coba ubah filter status atau kata kunci pencarian.'
              : 'Klik Generate Keys untuk membuat lisensi baru.'}
          </p>
        </div>
      </div>
    );
  }

  return (
    <div className={`surface-card keys-panel${loading ? ' is-refreshing' : ''}`} aria-busy={loading || undefined}>
      {loading && <div className="table-loading-bar" aria-hidden="true" />}
      <div className="table-scroll">
        <table className="admin-table responsive-table">
          <caption className="sr-only">Daftar serial key</caption>
          <thead>
            <tr>
              <th>License Key</th>
              <th>Plan / Duration</th>
              <th>Status</th>
              <th>HWID Binding</th>
              <th>Expires In</th>
              <th className="text-right">Actions</th>
            </tr>
          </thead>
          <tbody>
            {rows.map((k) => {
              const state = keyState(k, now);
              const expiry = countdown(k.expires_at, now);
              const rowBusy = busyKey === k.key;
              return (
                <tr key={k.id} aria-busy={rowBusy || undefined}>
                  <td data-label="Key">
                    <div className="cell-main">
                      <div className="cell-key">
                        <span className="mono key-code">{k.key}</span>
                        <CopyIconButton value={k.key} onCopy={onCopy} />
                      </div>
                      {k.note && <div className="cell-note">{k.note}</div>}
                    </div>
                  </td>
                  <td data-label="Plan" className="mono cell-dim">
                    <div className="cell-main">{planText(k)}</div>
                  </td>
                  <td data-label="Status">
                    <div className="cell-main">
                      <StatusBadge state={state} />
                    </div>
                  </td>
                  <td data-label="HWID">
                    <div className="cell-main">
                      {k.hwid ? (
                        <span className="hwid-chip" title={k.hwid}>
                          {k.hwid.length > 14 ? `${k.hwid.slice(0, 8)}…${k.hwid.slice(-3)}` : k.hwid}
                        </span>
                      ) : (
                        <span className="cell-muted">Unbound</span>
                      )}
                    </div>
                  </td>
                  <td data-label="Expires" className={`mono cell-dim${expiry.tone ? ' ' + expiry.tone : ''}`}>
                    <div className="cell-main">{state === 'REVOKED' ? 'Dibekukan' : expiry.text}</div>
                  </td>
                  <td data-label="Actions" className="text-right">
                    <div className="cell-main row-actions">
                      <button
                        type="button"
                        className="chip-btn"
                        onClick={() => onAction('reset', k)}
                        disabled={!k.hwid || rowBusy}
                        title={k.hwid ? 'Lepas ikatan HWID' : 'Key belum terikat'}
                      >
                        Reset HWID
                      </button>
                      {canExtend && (
                        <button
                          type="button"
                          className="chip-btn violet"
                          onClick={() => onAction('extend', k)}
                          title="Tambah 1 hari"
                          disabled={rowBusy}
                        >
                          Extend +1d
                        </button>
                      )}
                      <button
                        type="button"
                        className={`chip-btn ${k.banned ? 'emerald' : 'amber'}`}
                        onClick={() => onAction('ban', k)}
                        disabled={rowBusy}
                      >
                        {k.banned ? 'Restore' : 'Revoke'}
                      </button>
                      <button
                        type="button"
                        className="chip-btn"
                        onClick={() => onAction('edit', k)}
                        disabled={rowBusy}
                      >
                        Edit
                      </button>
                      <button
                        type="button"
                        className="copy-icon danger"
                        onClick={() => onAction('delete', k)}
                        title="Delete Key"
                        aria-label={`Delete ${k.key}`}
                        disabled={rowBusy}
                      >
                        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" aria-hidden="true">
                          <polyline points="3 6 5 6 21 6" />
                          <path d="M19 6l-1 14a2 2 0 01-2 2H8a2 2 0 01-2-2L5 6m3 0V4a2 2 0 012-2h4a2 2 0 012 2v2" />
                        </svg>
                      </button>
                    </div>
                  </td>
                </tr>
              );
            })}
          </tbody>
        </table>
      </div>
    </div>
  );
}
