'use client';

import { useState } from 'react';

const PLANS = [
  { value: '1d', label: '1 Hari', hours: 24, tag: '1D' },
  { value: '7d', label: '1 Minggu', hours: 24 * 7, tag: '7D' },
  { value: '30d', label: '1 Bulan', hours: 24 * 30, tag: '30D' },
  { value: 'custom', label: 'Custom Hours', hours: null, tag: 'H' },
];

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
  const [created, setCreated] = useState([]);
  const [copied, setCopied] = useState(false);

  if (!open) return null;

  function reset() {
    setPlan('7d');
    setHours('12');
    setQty('3');
    setNote('');
    setError('');
    setCreated([]);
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
    setError('');
    const preset = PLANS.find((p) => p.value === plan);
    const count = Math.min(50, Math.max(1, parseInt(qty, 10) || 1));
    let totalHours = preset.hours;
    if (plan === 'custom') {
      totalHours = Math.min(8760, Math.max(1, parseInt(hours, 10) || 12));
    }

    setBusy(true);
    try {
      const body = await onGenerate({
        count,
        duration_days: totalHours / 24,
        note: note.trim() || 'Generated via Admin',
      });
      setCreated(body.data?.keys || []);
    } catch (err) {
      setError(err.message);
    } finally {
      setBusy(false);
    }
  }

  const preset = PLANS.find((p) => p.value === plan);
  const summaryHours = plan === 'custom' ? parseInt(hours, 10) || 12 : preset.hours;
  const summary = `${summaryHours} jam · ${(summaryHours / 24).toFixed(2)} hari`;

  return (
    <div
      className="modal-backdrop active"
      role="dialog"
      aria-modal="true"
      aria-label="Generate keys"
      onClick={(e) => {
        if (e.target === e.currentTarget) close();
      }}
    >
      <div className="modal-panel surface-card gen-dialog">
        <div className="modal-head">
          <div>
            <div className="modal-kicker">Serial Key Generator</div>
            <h3 className="modal-title">Generate Lisensi Baru</h3>
          </div>
          <button type="button" className="icon-btn" onClick={close} aria-label="Tutup">
            <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
              <path strokeLinecap="round" strokeLinejoin="round" d="M6 18L18 6M6 6l12 12" />
            </svg>
          </button>
        </div>

        {created.length > 0 ? (
          <>
            <div className="dialog-body">
              <div className="paid-banner">
                <span className="paid-icon">✓</span>
                <div>
                  <div className="text-sm font-semibold text-emerald-300">
                    {created.length} serial key berhasil dibuat
                  </div>
                  <div className="text-xs text-emerald-400/80">{summary} sejak dibuat</div>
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
          <form onSubmit={submit}>
            <div className="dialog-body">
              <div className="field">
                <label className="field-label">Paket / Durasi</label>
                <div className="plan-choices">
                  {PLANS.map((p) => (
                    <button
                      key={p.value}
                      type="button"
                      className={`plan-choice${plan === p.value ? ' active' : ''}`}
                      onClick={() => setPlan(p.value)}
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
                    type="number"
                    min="1"
                    max="8760"
                    className="admin-input mono"
                    value={hours}
                    onChange={(e) => setHours(e.target.value)}
                  />
                </div>
              )}

              <div className="field-grid">
                <div className="field">
                  <label className="field-label" htmlFor="gen-qty">
                    Jumlah (1–50)
                  </label>
                  <input
                    id="gen-qty"
                    type="number"
                    min="1"
                    max="50"
                    className="admin-input mono"
                    value={qty}
                    onChange={(e) => setQty(e.target.value)}
                  />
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
              {error && <div className="alert alert-danger">{error}</div>}
            </div>

            <div className="dialog-actions">
              <button type="button" className="btn-ghost" onClick={close}>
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
