'use client';

import { useEffect, useState } from 'react';
import { countdown } from '@/lib/stats-client';

/**
 * Edit dialog replacing the old prompt() chain.
 * Saves { note, duration_days } — empty days clears the expiry (lifetime).
 * Mounted with `key={target.id}` by the caller, so the note is seeded from
 * props without a setState-in-effect.
 */
export default function EditDialog({ target, onClose, onSave }) {
  const [note, setNote] = useState(target?.note || '');
  const [days, setDays] = useState('');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  // 0 until the first timer tick so render stays pure.
  const [now, setNow] = useState(0);

  useEffect(() => {
    if (!target) return;
    const t = setTimeout(() => setNow(Date.now()), 0);
    return () => clearTimeout(t);
  }, [target]);

  if (!target) return null;

  async function save(e) {
    e.preventDefault();
    setBusy(true);
    setError('');
    try {
      await onSave(target.key, {
        note,
        duration_days: days.trim() === '' ? null : Number(days.trim()),
      });
      onClose();
    } catch (err) {
      setError(err.message);
    } finally {
      setBusy(false);
    }
  }

  const expiry = now ? countdown(target.expires_at, now) : { text: '—', tone: '' };

  return (
    <div
      className="modal-backdrop active"
      role="dialog"
      aria-modal="true"
      aria-label="Edit key"
      onClick={(e) => {
        if (e.target === e.currentTarget) onClose();
      }}
    >
      <form className="modal-panel surface-card edit-dialog" onSubmit={save}>
        <div className="modal-head">
          <div>
            <div className="modal-kicker">License Editor</div>
            <h3 className="modal-title mono key-code">{target.key}</h3>
          </div>
          <button type="button" className="icon-btn" onClick={onClose} aria-label="Tutup">
            <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
              <path strokeLinecap="round" strokeLinejoin="round" d="M6 18L18 6M6 6l12 12" />
            </svg>
          </button>
        </div>

        <div className="dialog-body">
          <div className="meta-grid">
            <div className="verify-cell">
              <div className="cell-label">Status</div>
              <div className="mono cell-strong">
                {target.banned ? 'Revoked' : expiry.tone === 'muted' ? 'Expired' : 'Active'}
              </div>
            </div>
            <div className="verify-cell">
              <div className="cell-label">Sisa aktif</div>
              <div className="mono cell-strong">{expiry.text}</div>
            </div>
          </div>

          <div className="field">
            <label htmlFor="edit-note" className="field-label">
              Catatan / Reseller
            </label>
            <input
              id="edit-note"
              type="text"
              className="admin-input"
              maxLength={200}
              value={note}
              onChange={(e) => setNote(e.target.value)}
            />
          </div>

          <div className="field">
            <label htmlFor="edit-days" className="field-label">
              Masa aktif dari sekarang (hari)
            </label>
            <input
              id="edit-days"
              type="number"
              className="admin-input mono"
              min="0.1"
              step="0.5"
              placeholder="kosongkan = lifetime"
              value={days}
              onChange={(e) => setDays(e.target.value)}
            />
            <p className="note">
              Mengisi angka akan menghitung ulang expiry dari sekarang. Kosongkan untuk menjadikan
              key lifetime.
            </p>
          </div>

          {error && <div className="alert alert-danger">{error}</div>}
        </div>

        <div className="dialog-actions">
          <button type="button" className="btn-ghost" onClick={onClose}>
            Batal
          </button>
          <button type="submit" className="btn-accent" disabled={busy}>
            {busy ? 'Menyimpan…' : 'Simpan perubahan'}
          </button>
        </div>
      </form>
    </div>
  );
}
