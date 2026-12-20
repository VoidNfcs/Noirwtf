'use client';

import CopyIconButton from './CopyIconButton';
import StatusBadge from './StatusBadge';
import { countdown, keyState, planText } from '@/lib/stats-client';

/**
 * Keys data table in the mockup style. `rows` is the current page; the empty
 * state appears when a search / filter matches nothing.
 * `now` is passed from the page so the countdowns share one clock per update.
 */
export default function KeysTable({ rows, onAction, onCopy, canExtend, now }) {

  if (rows.length === 0) {
    return (
      <div className="surface-card keys-panel">
        <div className="table-empty">
          <div className="table-empty-title">Tidak ada serial key ditemukan</div>
          <p className="table-empty-copy">Coba ubah filter status atau kata kunci pencarian.</p>
        </div>
      </div>
    );
  }

  return (
    <div className="surface-card keys-panel">
      <div className="table-scroll">
        <table className="admin-table">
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
              return (
                <tr key={k.id}>
                  <td>
                    <div className="cell-key">
                      <span className="mono key-code">{k.key}</span>
                      <CopyIconButton value={k.key} onCopy={onCopy} />
                    </div>
                    {k.note && <div className="cell-note">{k.note}</div>}
                  </td>
                  <td className="mono cell-dim">{planText(k)}</td>
                  <td>
                    <StatusBadge state={state} />
                  </td>
                  <td>
                    {k.hwid ? (
                      <span className="hwid-chip" title={k.hwid}>
                        {k.hwid.length > 14 ? `${k.hwid.slice(0, 8)}…${k.hwid.slice(-3)}` : k.hwid}
                      </span>
                    ) : (
                      <span className="cell-muted">Unbound</span>
                    )}
                  </td>
                  <td className={`mono cell-dim${expiry.tone ? ' ' + expiry.tone : ''}`}>
                    {state === 'REVOKED' ? 'Dibekukan' : expiry.text}
                  </td>
                  <td className="text-right">
                    <div className="row-actions">
                      <button
                        type="button"
                        className="chip-btn"
                        onClick={() => onAction('reset', k)}
                        disabled={!k.hwid}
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
                        >
                          Extend +1d
                        </button>
                      )}
                      <button
                        type="button"
                        className={`chip-btn ${k.banned ? 'emerald' : 'amber'}`}
                        onClick={() => onAction('ban', k)}
                      >
                        {k.banned ? 'Restore' : 'Revoke'}
                      </button>
                      <button type="button" className="chip-btn" onClick={() => onAction('edit', k)}>
                        Edit
                      </button>
                      <button
                        type="button"
                        className="copy-icon danger"
                        onClick={() => onAction('delete', k)}
                        title="Delete Key"
                        aria-label={`Delete ${k.key}`}
                      >
                        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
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
