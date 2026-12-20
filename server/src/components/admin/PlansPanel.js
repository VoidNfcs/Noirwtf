'use client';

import { useState } from 'react';
import PlanCard from './PlanCard';
import Toggle from './Toggle';
import { planLabel } from '@/lib/format';

const MAX_DAYS = 36_500;
const MAX_PRICE = 100_000_000;
const TRIAL_MIN = 0.1;
const TRIAL_MAX = 720;

function parseDays(raw) {
  return Number(String(raw ?? '').trim().replace(',', '.'));
}

function validatePlan(plan, d = {}) {
  const errors = {};
  if (d.name !== undefined) {
    const name = String(d.name).trim().replace(/\s+/g, ' ');
    if (!name) errors.name = 'Nama tidak boleh kosong';
    else if (name.length > 60) errors.name = 'Nama maksimal 60 karakter';
  }
  if (d.price !== undefined) {
    const raw = String(d.price).trim();
    const price = Number(raw);
    if (raw === '' || !/^\d+$/.test(raw) || !Number.isSafeInteger(price) || price > MAX_PRICE) {
      errors.price = `Harga harus angka bulat 0–${MAX_PRICE.toLocaleString('id-ID')}`;
    }
  }
  if (d.days !== undefined) {
    const raw = String(d.days).trim().replace(',', '.');
    const days = Number(raw);
    if (raw === '' || !Number.isFinite(days) || days <= 0) {
      errors.days = 'Durasi harus angka lebih dari 0';
    } else if (days > MAX_DAYS) {
      errors.days = `Durasi maksimal ${MAX_DAYS} hari`;
    }
  }
  return errors;
}

/**
 * Prices + trial tab. Plan edits are collected locally and written on
 * "Save Changes" (PATCH /plans/:id), so the store sees one consistent update.
 * Invalid fields block the save and are highlighted per card instead of being
 * dropped silently. Trial settings save through PATCH /settings; 0 disables
 * the free trial everywhere.
 */
export default function PlansPanel({ plans, onSave, settings, onSaveSettings, refreshing = false }) {
  const [draft, setDraft] = useState({});
  const [errors, setErrors] = useState({});
  const [serverErrors, setServerErrors] = useState({});
  const [saving, setSaving] = useState(false);
  const [status, setStatus] = useState(null);

  // Trial draft is keyed by the saved value, so it re-syncs automatically
  // whenever `settings` arrives or changes without a setState-in-effect.
  const savedTrial = String(settings?.trial_hours ?? '');
  const [trialEdit, setTrialEdit] = useState(null);
  const trialValue = trialEdit && trialEdit.base === savedTrial ? trialEdit.value : savedTrial;
  const lastPositive =
    trialEdit && trialEdit.base === savedTrial
      ? trialEdit.lastPositive
      : Number(savedTrial) > 0
        ? savedTrial
        : '1';
  const trialEnabled = Number(String(trialValue).replace(',', '.')) > 0;
  const [trialSaving, setTrialSaving] = useState(false);
  const [trialStatus, setTrialStatus] = useState(null);

  function updateTrial(value, positive = lastPositive) {
    setTrialEdit({
      base: savedTrial,
      value,
      lastPositive: Number(String(value).replace(',', '.')) > 0 ? value : positive || '1',
    });
    setTrialStatus(null);
  }

  function change(id, patch) {
    const plan = plans.find((p) => p.id === id);
    setDraft((d) => {
      const next = { ...(d[id] || {}), ...patch };
      if (plan) {
        if (next.name !== undefined && next.name === plan.name) delete next.name;
        if (next.price !== undefined && next.price === String(plan.price_idr)) delete next.price;
        const originalDays = plan.minutes
          ? String(Number((plan.minutes / 1440).toFixed(4)))
          : String(plan.duration_days);
        if (next.days !== undefined && next.days === originalDays) delete next.days;
        if (next.active !== undefined && next.active === plan.active) delete next.active;
      }
      const copy = { ...d };
      if (Object.keys(next).length) copy[id] = next;
      else delete copy[id];
      return copy;
    });
    setErrors((e) => {
      if (!e[id]) return e;
      const copy = { ...e };
      delete copy[id];
      return copy;
    });
    setServerErrors((e) => {
      if (!e[id]) return e;
      const copy = { ...e };
      delete copy[id];
      return copy;
    });
    setStatus(null);
  }

  function reset() {
    setDraft({});
    setErrors({});
    setServerErrors({});
    setStatus(null);
  }

  async function savePlans() {
    const ids = Object.keys(draft);
    if (!ids.length || saving) return;

    const nextErrors = {};
    const invalidNames = [];
    for (const id of ids) {
      const plan = plans.find((p) => String(p.id) === String(id));
      if (!plan) continue;
      const errs = validatePlan(plan, draft[id]);
      if (Object.keys(errs).length) {
        nextErrors[plan.id] = errs;
        invalidNames.push(plan.name);
      }
    }
    setErrors(nextErrors);
    if (invalidNames.length) {
      setStatus({
        kind: 'err',
        text: `Periksa isian yang ditandai sebelum menyimpan (${invalidNames.join(', ')}).`,
      });
      return;
    }

    setSaving(true);
    setStatus(null);
    const failures = [];
    const savedIds = [];
    const failedServer = {};
    for (const id of ids) {
      const plan = plans.find((p) => String(p.id) === String(id));
      if (!plan) continue;
      const d = draft[id];
      const payload = {};
      if (d.name !== undefined) payload.name = d.name.trim().replace(/\s+/g, ' ');
      if (d.price !== undefined) payload.price_idr = Number(d.price);
      if (d.days !== undefined) payload.duration_days = parseDays(d.days);
      if (d.active !== undefined) payload.active = d.active;
      if (!Object.keys(payload).length) continue;
      try {
        await onSave(id, payload);
        savedIds.push(id);
      } catch (err) {
        failures.push(`${plan.name}: ${err.message}`);
        failedServer[plan.id] = err.message;
      }
    }
    setSaving(false);
    setDraft((d) => {
      const next = { ...d };
      for (const id of savedIds) delete next[id];
      return next;
    });
    setServerErrors(failedServer);
    setStatus(
      failures.length
        ? { kind: 'err', text: failures.join(' · ') }
        : { kind: 'ok', text: 'Harga tersimpan — sudah tampil di landing page' },
    );
  }

  async function saveTrial() {
    if (!settings || trialSaving) return;
    const raw = String(trialValue).trim().replace(',', '.');
    const hours = Number(raw);
    const valid =
      raw !== '' &&
      Number.isFinite(hours) &&
      (hours === 0 || (hours >= TRIAL_MIN && hours <= TRIAL_MAX));
    if (!valid) {
      setTrialStatus({
        kind: 'err',
        text: `Durasi trial harus 0 (nonaktif) atau antara ${TRIAL_MIN}–${TRIAL_MAX} jam.`,
      });
      return;
    }
    const normalized = String(Number(hours.toFixed(3)));
    setTrialSaving(true);
    setTrialStatus(null);
    try {
      await onSaveSettings({ trial_hours: normalized });
      setTrialEdit(null);
      setTrialStatus({
        kind: 'ok',
        text: hours > 0 ? `Trial diatur ke ${normalized} jam` : 'Trial gratis dinonaktifkan',
      });
    } catch (err) {
      setTrialStatus({ kind: 'err', text: err.message || 'Gagal menyimpan konfigurasi trial' });
    } finally {
      setTrialSaving(false);
    }
  }

  const hasDraft = Object.keys(draft).length > 0;
  const disabled = saving || refreshing;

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
          <button
            type="button"
            className="btn-emerald"
            onClick={savePlans}
            disabled={disabled || !hasDraft}
          >
            {saving ? 'Menyimpan…' : 'Save Changes'}
          </button>
        </div>
      </div>

      {status && (
        <div className={`inline-status ${status.kind}`} role="status" aria-live="polite">
          {status.text}
        </div>
      )}

      <div className="price-cards-grid">
        {plans.map((p) => (
          <PlanCard
            key={p.id}
            plan={p}
            draft={draft[p.id] || {}}
            errors={{ ...(errors[p.id] || {}), ...(serverErrors[p.id] ? { form: serverErrors[p.id] } : {}) }}
            onChange={(patch) => change(p.id, patch)}
            disabled={disabled}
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
            Atur durasi key trial gratis yang dapat diklaim pengunjung di halaman depan. Matikan
            toggle atau isi 0 untuk menonaktifkan trial gratis.
          </p>
          <div className="trial-config-note mono">
            Tersimpan:{' '}
            {settings && Number(settings.trial_hours) > 0
              ? `aktif ${settings.trial_hours} jam`
              : 'nonaktif'}{' '}
            · file: {settings?.download_file || '—'}
          </div>
        </div>

        <div className="trial-config-controls">
          <div className="field trial-hours-field">
            <label htmlFor="trial-hours" className="field-label">
              Durasi (Jam)
            </label>
            <input
              id="trial-hours"
              type="text"
              inputMode="decimal"
              autoComplete="off"
              className="admin-input mono"
              value={trialValue}
              disabled={trialSaving || refreshing}
              onChange={(e) => updateTrial(e.target.value.replace(/[^\d.,]/g, ''))}
            />
          </div>
          <Toggle
            checked={trialEnabled}
            onChange={(on) => updateTrial(on ? lastPositive || '1' : '0', lastPositive)}
            label={trialEnabled ? 'Aktif' : 'Nonaktif'}
            ariaLabel="Aktifkan trial gratis"
            tone="violet"
            disabled={trialSaving || refreshing}
          />
          <button
            type="button"
            className="btn-ghost trial-save-btn"
            onClick={saveTrial}
            disabled={trialSaving || refreshing || !settings}
          >
            {trialSaving ? 'Menyimpan…' : 'Simpan trial'}
          </button>
        </div>
      </div>

      {trialStatus && (
        <div className={`inline-status ${trialStatus.kind}`} role="status" aria-live="polite">
          {trialStatus.text}
        </div>
      )}

      <p className="note prices-foot">
        Format yang sama untuk semua paket: {plans.map((p) => planLabel(p)).join(' · ')}. Yang
        membedakan tiap paket hanya durasinya.
      </p>
    </div>
  );
}
