'use client';

import { useEffect, useRef, useState } from 'react';
import { countdown } from '@/lib/stats-client';
import useDialog from './useDialog';

const MAX_DAYS = 36_500;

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
  const [daysError, setDaysError] = useState('');
  // 0 until the first timer tick so render stays pure.
  const [now, setNow] = useState(0);
  const noteRef = useRef(null);
  const panelRef = useDialog({
    active: Boolean(target),
    onClose: close,
    busy,
    initialFocusRef: noteRef,
  });

  useEffect(() => {
    if (!target) return undefined;
    const t = setTimeout(() => setNow(Date.now()), 0);
    return () => clearTimeout(t);
  }, [target]);

  if (!target) return null;

  function close() {
    if (busy) return;
    onClose();
  }

  async function save(e) {
    e.preventDefault();
    if (busy) return;
    const raw = days.trim().replace(',', '.');
    let durationDays = null;
    if (raw !== '') {
      const n = Number(raw);
      if (!Number.isFinite(n) || n <= 0) {
        setDaysError('Masa aktif harus angka lebih dari 0, atau kosongkan untuk lifetime');
        return;
      }
      if (n > MAX_DAYS) {
        setDaysError(`Masa aktif maksimal ${MAX_DAYS.toLocaleString('id-ID')} hari`);
        return;
      }
      durationDays = n;
    }
    setDaysError('');
    setError('');
    setBusy(true);
    try {
      await onSave(target.key, { note, duration_days: durationDays });
      onClose();
    } catch (err) {
      setError(err?.message || 'Gagal menyimpan perubahan');
    } finally {
      setBusy(false);
    }
  }

  const expiry = now ? countdown(target.expires_at, now) : { text: '—', tone: '' };

  return (
    <div
      className="modal-backdrop active"
      onClick={(e) => {
        if (e.target === e.currentTarget) close();
      }}
    >
      <form
        className="modal-panel surface-card edit-dialog"
        role="dialog"
        aria-modal="true"
        aria-labelledby="edit-title"
        tabIndex={-1}
        ref={panelRef}
        onSubmit={save}
        noValidate
      >
        <div className="modal-head">
          <div className="modal-head-copy">
            <div className="modal-kicker">License Editor</div>
            <h3 className="modal-title mono key-code" id="edit-title">
              {target.key}
            </h3>
          </div>
          <button type="button" className="icon-btn" onClick={close} disabled={busy} aria-label="Tutup">
            <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" aria-hidden="true">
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
              ref={noteRef}
              type="text"
              className="admin-input"
              maxLength={200}
              value={note}
              disabled={busy}
              onChange={(e) => setNote(e.target.value)}
            />
          </div>

          <div className="field">
            <label htmlFor="edit-days" className="field-label">
              Masa aktif dari sekarang (hari)
            </label>
            <input
              id="edit-days"
              type="text"
              inputMode="decimal"
              autoComplete="off"
              maxLength={12}
              className={`admin-input mono${daysError ? ' has-error' : ''}`}
              placeholder="kosongkan = lifetime"
              value={days}
              disabled={busy}
              aria-invalid={daysError ? 'true' : undefined}
              aria-describedby={daysError ? 'edit-days-err' : 'edit-days-hint'}
              onChange={(e) => {
                setDays(e.target.value);
                setDaysError('');
              }}
            />
            {daysError ? (
              <p className="field-error" id="edit-days-err">
                {daysError}
              </p>
            ) : (
              <p className="note" id="edit-days-hint">
                Mengisi angka akan menghitung ulang expiry dari sekarang. Kosongkan untuk menjadikan
                key lifetime.
              </p>
            )}
          </div>

          {error && (
            <div className="alert alert-danger" role="alert">
              {error}
            </div>
          )}
        </div>

        <div className="dialog-actions">
          <button type="button" className="btn-ghost" onClick={close} disabled={busy}>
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
