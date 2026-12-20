'use client';

import { useState } from 'react';
import PlanCard from './PlanCard';
import Toggle from './Toggle';
import { planLabel } from '@/lib/format';

/**
 * Prices + trial tab. Plan edits are collected locally and written on
 * "Save Changes" (PATCH /plans/:id), so the store sees one consistent update.
 * Trial settings save through PATCH /settings.
 */
export default function PlansPanel({ plans, onSave, settings, onSaveSettings }) {
  const [draft, setDraft] = useState({});
  const [filters, setFilters] = useState({});
  const [saving, setSaving] = useState(false);
  const [status, setStatus] = useState(null);

  const [trialHours, setTrialHours] = useState(settings?.trial_hours ?? '');
  const [trialSaving, setTrialSaving] = useState(false);
  const [trialStatus, setTrialStatus] = useState(null);

  function change(id, patch) {
    setDraft((d) => ({ ...d, [id]: { ...(d[id] || {}), ...patch } }));
    setStatus(null);
  }

  function reset() {
    setDraft({});
    setStatus(null);
  }

  async function savePlans() {
    const ids = Object.keys(draft);
    if (!ids.length) return;
    setSaving(true);
    setStatus(null);
    const failures = [];
    for (const id of ids) {
      const d = draft[id];
      const payload = {};
      if (d.name !== undefined && d.name.trim()) payload.name = d.name.trim();
      if (d.price_idr !== undefined) {
        const price = Number(d.price_idr);
        if (Number.isInteger(price) && price >= 0) payload.price_idr = price;
      }
      if (d.duration_days !== undefined) payload.duration_days = d.duration_days;
      if (d.active !== undefined) payload.active = d.active;
      if (!Object.keys(payload).length) continue;
      try {
        await onSave(id, payload);
      } catch (err) {
        failures.push(err.message);
      }
    }
    setSaving(false);
    setDraft({});
    setStatus(failures.length ? { kind: 'err', text: failures[0] } : { kind: 'ok', text: 'Harga tersimpan — sudah tampil di landing page' });
  }

  async function saveTrial() {
    if (!settings) return;
    setTrialSaving(true);
    setTrialStatus(null);
    try {
      await onSaveSettings({ ...settings, trial_hours: String(trialHours) });
      setTrialStatus({ kind: 'ok', text: `Trial diatur ke ${trialHours} jam` });
    } catch (err) {
      setTrialStatus({ kind: 'err', text: err.message });
    } finally {
      setTrialSaving(false);
    }
  }

  const hasDraft = Object.keys(draft).length > 0;

  return (
    <div className="prices-tab">
      <div className="prices-head">
        <div>
          <h2 className="panel-title">Store Pricing &amp; Trial Config</h2>
          <p className="panel-copy">
            Perubahan harga langsung tersinkronisasi ke landing page dan checkout QRIS.
          </p>
        </div>
        <div className="prices-actions">
          {hasDraft && (
            <button type="button" className="btn-ghost" onClick={reset} disabled={saving}>
              Reset
            </button>
          )}
          <button type="button" className="btn-emerald" onClick={savePlans} disabled={saving || !hasDraft}>
            {saving ? 'Menyimpan…' : 'Save Changes'}
          </button>
        </div>
      </div>

      {status && (
        <div className={`inline-status ${status.kind}`}>
          {status.text}
        </div>
      )}

      <div className="price-cards-grid">
        {plans.map((p) => (
          <PlanCard
            key={p.id}
            plan={p}
            draft={draft[p.id] || {}}
            filter={filters[p.id] || null}
            onFilter={(kind) =>
              setFilters((f) => {
                if (f[p.id] === kind) {
                  const next = { ...f };
                  delete next[p.id];
                  return next;
                }
                return { ...f, [p.id]: kind };
              })
            }
            onChange={(patch) => change(p.id, patch)}
          />
        ))}
      </div>

      <div className="surface-card trial-config">
        <div className="trial-config-copy">
          <div className="trial-config-title-row">
            <h3 className="trial-config-title">Free Trial Configuration</h3>
            <span className="tag-chip violet">1x per IP / Jaringan</span>
          </div>
          <p className="panel-copy">
            Atur durasi key trial gratis yang dapat diklaim pengunjung di halaman depan.
          </p>
          <div className="trial-config-note mono">
            Aktif: {settings?.trial_hours ? `${settings.trial_hours} jam` : '—'} ·{' '}
            {settings?.download_file ? `file: ${settings.download_file}` : ''}
          </div>
        </div>

        <div className="trial-config-controls">
          <div className="field trial-hours-field">
            <label htmlFor="trial-hours" className="field-label">
              Durasi (Jam)
            </label>
            <input
              id="trial-hours"
              type="number"
              className="admin-input mono"
              min="0.1"
              step="0.5"
              value={trialHours}
              onChange={(e) => {
                setTrialHours(e.target.value);
                setTrialStatus(null);
              }}
            />
          </div>
          <Toggle
            checked={Number(trialHours) > 0}
            onChange={(on) => {
              setTrialHours(on ? (Number(trialHours) > 0 ? trialHours : '1') : '0');
              setTrialStatus(null);
            }}
            label={Number(trialHours) > 0 ? 'Aktif' : 'Nonaktif'}
            tone="violet"
          />
          <button
            type="button"
            className="btn-ghost"
            onClick={saveTrial}
            disabled={trialSaving || !settings}
          >
            {trialSaving ? 'Menyimpan…' : 'Simpan trial'}
          </button>
        </div>
      </div>

      {trialStatus && <div className={`inline-status ${trialStatus.kind}`}>{trialStatus.text}</div>}

      <p className="note prices-foot">
        Format yang sama untuk semua paket: {plans.map((p) => planLabel(p)).join(' · ')}. Yang
        membedakan tiap paket hanya durasinya.
      </p>
    </div>
  );
}
