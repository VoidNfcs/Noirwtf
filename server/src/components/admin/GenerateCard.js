'use client';

import { useState } from 'react';

/** Generate-keys card with the copyable output list. */
export default function GenerateCard({ onGenerate, onStatus }) {
  const [count, setCount] = useState('1');
  const [days, setDays] = useState('');
  const [note, setNote] = useState('');
  const [keys, setKeys] = useState([]);
  const [busy, setBusy] = useState(false);
  const [copied, setCopied] = useState(false);

  async function submit(e) {
    e.preventDefault();
    const n = parseInt(count, 10) || 1;
    const payload = { count: n };
    if (days.trim() !== '') payload.duration_days = Number(days.trim());
    if (note.trim() !== '') payload.note = note.trim();

    setBusy(true);
    try {
      const body = await onGenerate(payload);
      const created = body.data?.keys || [];
      setKeys(created);
      setCopied(false);
      onStatus(`Generated ${created.length} key(s)`, 'ok');
    } catch (err) {
      onStatus(err.message, 'err');
    } finally {
      setBusy(false);
    }
  }

  async function copy() {
    try {
      await navigator.clipboard.writeText(keys.join('\n'));
      setCopied(true);
      onStatus('Copied to clipboard', 'ok');
    } catch {
      onStatus('Copy failed - select the text manually', 'err');
    }
  }

  return (
    <div className="card">
      <form className="form-row" onSubmit={submit}>
        <div style={{ flex: '0 0 90px' }}>
          <label htmlFor="count">Count</label>
          <input
            id="count"
            type="number"
            min="1"
            max="1000"
            value={count}
            onChange={(e) => setCount(e.target.value)}
            style={{ width: '100%' }}
          />
        </div>
        <div style={{ flex: '0 0 130px' }}>
          <label htmlFor="days">Expiry (days)</label>
          <input
            id="days"
            type="number"
            min="1"
            step="1"
            placeholder="lifetime"
            value={days}
            onChange={(e) => setDays(e.target.value)}
            style={{ width: '100%' }}
          />
        </div>
        <div className="grow">
          <label htmlFor="note">Note</label>
          <input
            id="note"
            type="text"
            maxLength={200}
            placeholder="optional, e.g. wave 1"
            value={note}
            onChange={(e) => setNote(e.target.value)}
            style={{ width: '100%' }}
          />
        </div>
        <button type="submit" className="primary" disabled={busy}>
          {busy ? 'Generating...' : 'Generate keys'}
        </button>
      </form>

      {keys.length > 0 && (
        <div className="keys-out">
          <div
            style={{ display: 'flex', justifyContent: 'space-between', alignItems: 'center', gap: 8 }}
          >
            <span className="hint">{keys.length} key(s) generated</span>
            <button type="button" className="small" onClick={copy}>
              {copied ? 'Copied' : 'Copy'}
            </button>
          </div>
          <pre>{keys.join('\n')}</pre>
        </div>
      )}
    </div>
  );
}
