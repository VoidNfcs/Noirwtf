'use client';

import { useRef, useState } from 'react';
import useDialog from './useDialog';

const PLANS = [
  { value: '1d', label: '1 Hari', hours: 24 },
  { value: '7d', label: '1 Minggu', hours: 24 * 7 },
  { value: '30d', label: '1 Bulan', hours: 24 * 30 },
  { value: 'custom', label: 'Custom Hours', hours: null },
];
const MAX_CUSTOM_HOURS = 8760;

function summaryText(totalHours) {
  const h = Number(totalHours.toFixed(2));
  const d = Number((totalHours / 24).toFixed(4));
  return `${h} jam · ${d} hari`;
}

/**
 * Generate-keys dialog. Builds the real POST /admin/keys payload
 * ({ count, duration_days, note }) and returns the created keys for the result
 * view. Prefix is a cosmetic label: the server key format is NOIR-XXXX-XXXX.
 */
export default function GenerateDialog({ open, onClose, onGenerate }) {
  const [plan, setPlan] = useState('7d');
  const [hours, setHours] = useState('12');
  const [qty, setQty] = useState('3');
  const [note, setNote] = useState('');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [fieldErrors, setFieldErrors] = useState({});
  const [created, setCreated] = useState([]);
  const [createdSummary, setCreatedSummary] = useState('');
  const [copied, setCopied] = useState(false);
  const firstChoiceRef = useRef(null);
  const panelRef = useDialog({
    active: open,
    onClose: close,
    busy,
    initialFocusRef: firstChoiceRef,
  });

  if (!open) return null;

  function reset() {
    setPlan('7d');
    setHours('12');
    setQty('3');
    setNote('');
    setError('');
    setFieldErrors({});
    setCreated([]);
    setCreatedSummary('');
    setCopied(false);
  }

  function close() {
    if (busy) return;
    reset();
    onClose();
  }

  async function copy() {
    try {
      await navigator.clipboard.writeText(created.join('\n'));
      setCopied(true);
    } catch {
      setError('Gagal menyalin — salin manual dari daftar di bawah');
    }
  }

  async function submit(e) {
    e.preventDefault();
    if (busy) return;
    const preset = PLANS.find((p) => p.value === plan);
    const errs = {};
    const countNum = Number(qty);
    if (!Number.isInteger(countNum) || countNum < 1 || countNum > 50) {
      errs.qty = 'Jumlah harus bilangan bulat 1–50';
    }
    let totalHours = preset?.hours ?? null;
    if (plan === 'custom') {
      const h = Number(String(hours).trim().replace(',', '.'));
      if (!Number.isFinite(h) || h <= 0) {
        errs.hours = 'Durasi harus angka lebih dari 0';
      } else if (h > MAX_CUSTOM_HOURS) {
        errs.hours = `Durasi maksimal ${MAX_CUSTOM_HOURS.toLocaleString('id-ID')} jam`;
      } else {
        totalHours = h;
      }
    }
    if (Object.keys(errs).length) {
      setFieldErrors(errs);
      setError('');
      return;
    }

    setFieldErrors({});
    setError('');
    setBusy(true);
    try {
      const body = await onGenerate({
        count: countNum,
        duration_days: Math.round((totalHours / 24) * 1e6) / 1e6,
        note: note.trim() || 'Generated via Admin',
      });
      setCreatedSummary(summaryText(totalHours));
      setCreated(body.data?.keys || []);
    } catch (err) {
      setError(err?.message || 'Gagal generate keys');
    } finally {
      setBusy(false);
    }
  }

  const preset = PLANS.find((p) => p.value === plan);
  const customNumber = Number(String(hours).trim().replace(',', '.'));
  const summaryHours =
    plan === 'custom'
      ? Number.isFinite(customNumber) && customNumber > 0 && customNumber <= MAX_CUSTOM_HOURS
        ? customNumber
        : null
      : preset.hours;
  const summary = summaryHours ? summaryText(summaryHours) : 'Durasi belum valid';

  return (
    <div
      className="modal-backdrop active"
      onClick={(e) => {
        if (e.target === e.currentTarget) close();
      }}
    >
      <div
        className="modal-panel surface-card gen-dialog"
        role="dialog"
        aria-modal="true"
        aria-labelledby="gen-title"
        tabIndex={-1}
        ref={panelRef}
      >
        <div className="modal-head">
          <div>
            <div className="modal-kicker">Serial Key Generator</div>
            <h3 className="modal-title" id="gen-title">
              Generate Lisensi Baru
            </h3>
          </div>
          <button type="button" className="icon-btn" onClick={close} disabled={busy} aria-label="Tutup">
            <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" aria-hidden="true">
              <path strokeLinecap="round" strokeLinejoin="round" d="M6 18L18 6M6 6l12 12" />
            </svg>
          </button>
        </div>

        {created.length > 0 ? (
          <>
            <div className="dialog-body">
              <div className="paid-banner">
                <span className="paid-icon" aria-hidden="true">
                  <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="3">
                    <path strokeLinecap="round" strokeLinejoin="round" d="M5 13l4 4L19 7" />
                  </svg>
                </span>
                <div>
                  <div className="text-sm font-semibold text-emerald-300">
                    {created.length} serial key berhasil dibuat
                  </div>
                  <div className="text-xs text-emerald-400/80">
                    {createdSummary} sejak dibuat
                  </div>
                </div>
              </div>
              <div className="keys-out">
                <div className="keys-out-head">
                  <span className="note">{created.length} key(s)</span>
                  <button type="button" className="btn-ghost btn-compact" onClick={copy}>
                    {copied ? 'Disalin ✓' : 'Copy semua'}
                  </button>
                </div>
                <pre>{created.join('\n')}</pre>
              </div>
              {error && (
                <div className="alert alert-danger" role="alert">
                  {error}
                </div>
              )}
            </div>
            <div className="dialog-actions">
              <button type="button" className="btn-ghost" onClick={reset}>
                Generate lagi
              </button>
              <button type="button" className="btn-accent" onClick={close}>
                Selesai
              </button>
            </div>
          </>
        ) : (
          <form onSubmit={submit} noValidate>
            <div className="dialog-body">
              <div className="field">
                <span className="field-label" id="gen-plan-label">
                  Paket / Durasi
                </span>
                <div className="plan-choices" role="group" aria-labelledby="gen-plan-label">
                  {PLANS.map((p, index) => (
                    <button
                      key={p.value}
                      ref={index === 0 ? firstChoiceRef : undefined}
                      type="button"
                      className={`plan-choice${plan === p.value ? ' active' : ''}`}
                      aria-pressed={plan === p.value}
                      onClick={() => {
                        setPlan(p.value);
                        setFieldErrors((prev) => {
                          if (!prev.hours) return prev;
                          const next = { ...prev };
                          delete next.hours;
                          return next;
                        });
                      }}
                    >
                      {p.label}
                    </button>
                  ))}
                </div>
              </div>

              {plan === 'custom' && (
                <div className="field">
                  <label className="field-label" htmlFor="gen-hours">
                    Durasi kustom (jam)
                  </label>
                  <input
                    id="gen-hours"
                    type="text"
                    inputMode="decimal"
                    autoComplete="off"
                    maxLength={8}
                    className={`admin-input mono${fieldErrors.hours ? ' has-error' : ''}`}
                    value={hours}
                    aria-invalid={fieldErrors.hours ? 'true' : undefined}
                    aria-describedby={fieldErrors.hours ? 'gen-hours-err' : undefined}
                    onChange={(e) => {
                      setHours(e.target.value);
                      setFieldErrors((prev) => {
                        if (!prev.hours) return prev;
                        const next = { ...prev };
                        delete next.hours;
                        return next;
                      });
                    }}
                  />
                  {fieldErrors.hours && (
                    <p className="field-error" id="gen-hours-err">
                      {fieldErrors.hours}
                    </p>
                  )}
                </div>
              )}

              <div className="field-grid">
                <div className="field">
                  <label className="field-label" htmlFor="gen-qty">
                    Jumlah (1–50)
                  </label>
                  <input
                    id="gen-qty"
                    type="text"
                    inputMode="numeric"
                    autoComplete="off"
                    maxLength={3}
                    className={`admin-input mono${fieldErrors.qty ? ' has-error' : ''}`}
                    value={qty}
                    aria-invalid={fieldErrors.qty ? 'true' : undefined}
                    aria-describedby={fieldErrors.qty ? 'gen-qty-err' : undefined}
                    onChange={(e) => {
                      setQty(e.target.value.replace(/\D/g, ''));
                      setFieldErrors((prev) => {
                        if (!prev.qty) return prev;
                        const next = { ...prev };
                        delete next.qty;
                        return next;
                      });
                    }}
                  />
                  {fieldErrors.qty && (
                    <p className="field-error" id="gen-qty-err">
                      {fieldErrors.qty}
                    </p>
                  )}
                </div>
                <div className="field">
                  <label className="field-label" htmlFor="gen-prefix">
                    Prefix (label)
                  </label>
                  <input
                    id="gen-prefix"
                    type="text"
                    className="admin-input mono"
                    value="NOIR"
                    readOnly
                    title="Format key server selalu NOIR-XXXX-XXXX"
                  />
                </div>
              </div>

              <div className="field">
                <label className="field-label" htmlFor="gen-note">
                  Catatan / Reseller (opsional)
                </label>
                <input
                  id="gen-note"
                  type="text"
                  maxLength={200}
                  className="admin-input"
                  placeholder="misal: Giveaway Discord / Reseller A"
                  value={note}
                  onChange={(e) => setNote(e.target.value)}
                />
              </div>

              <div className="gen-summary mono">{summary}</div>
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
                {busy ? 'Generating…' : 'Generate Sekarang'}
              </button>
            </div>
          </form>
        )}
      </div>
    </div>
  );
}
