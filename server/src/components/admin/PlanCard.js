'use client';

import Toggle from './Toggle';
import { planLabel, rupiah } from '@/lib/format';

/**
 * One editable price card. Edits stay in the parent draft until Save Changes;
 * the duration editor keeps the plan day-based or minute-based (never both).
 */
export default function PlanCard({ plan, draft, errors = {}, onChange, disabled = false }) {
  const name = draft.name ?? plan.name;
  const price = draft.price ?? String(plan.price_idr);
  const active = draft.active ?? plan.active;
  const originalDays = plan.minutes
    ? String(Number((plan.minutes / 1440).toFixed(4)))
    : String(plan.duration_days);
  const days = draft.days ?? originalDays;
  const parsedDays = Number(String(days).trim().replace(',', '.'));
  const minutesPreview = draft.days === undefined && plan.minutes ? plan.minutes : undefined;
  const label = planLabel({
    minutes: minutesPreview,
    duration_days: Number.isFinite(parsedDays) && parsedDays > 0 ? parsedDays : plan.duration_days,
  });
  const priceNumber = Number(String(price).trim());
  const shownPrice = Number.isFinite(priceNumber) ? priceNumber : 0;

  return (
    <div className={`surface-card plan-edit${disabled ? ' is-disabled' : ''}`}>
      <div className="plan-edit-head">
        <div className="plan-edit-title">
          <span className="plan-edit-name">{draft.name?.trim() || plan.name}</span>
          <span className="plan-code-tag">code: {plan.code}</span>
        </div>
        <Toggle
          checked={active}
          onChange={(on) => onChange({ active: on })}
          ariaLabel={`Tampilkan paket ${plan.name} di toko`}
          tone="emerald"
          disabled={disabled}
        />
      </div>

      <div className="field">
        <label className="field-label" htmlFor={`price-${plan.id}`}>
          Harga (IDR)
        </label>
        <div className="price-input-wrap">
          <span className="price-prefix">Rp</span>
          <input
            id={`price-${plan.id}`}
            type="text"
            inputMode="numeric"
            autoComplete="off"
            className="admin-input mono price-input"
            value={price}
            disabled={disabled}
            aria-invalid={Boolean(errors.price) || undefined}
            aria-describedby={errors.price ? `price-${plan.id}-error` : undefined}
            onChange={(e) => onChange({ price: e.target.value.replace(/\D/g, '').slice(0, 9) })}
          />
        </div>
        {errors.price && (
          <p className="field-error" id={`price-${plan.id}-error`} role="alert">
            {errors.price}
          </p>
        )}
      </div>

      <div className="field-grid">
        <div className="field">
          <label className="field-label" htmlFor={`days-${plan.id}`}>
            Durasi (hari)
          </label>
          <input
            id={`days-${plan.id}`}
            type="text"
            inputMode="decimal"
            autoComplete="off"
            className="admin-input mono"
            value={days}
            disabled={disabled}
            aria-invalid={Boolean(errors.days) || undefined}
            aria-describedby={errors.days ? `days-${plan.id}-error` : undefined}
            onChange={(e) => onChange({ days: e.target.value.replace(/[^\d.,]/g, '').slice(0, 12) })}
          />
          {errors.days ? (
            <p className="field-error" id={`days-${plan.id}-error`} role="alert">
              {errors.days}
            </p>
          ) : (
            <p className="field-hint">Boleh desimal, mis. 7 atau 0,5</p>
          )}
        </div>
        <div className="field">
          <label className="field-label" htmlFor={`name-${plan.id}`}>
            Nama tampil
          </label>
          <input
            id={`name-${plan.id}`}
            type="text"
            maxLength={60}
            className="admin-input"
            value={name}
            disabled={disabled}
            aria-invalid={Boolean(errors.name) || undefined}
            aria-describedby={errors.name ? `name-${plan.id}-error` : undefined}
            onChange={(e) => onChange({ name: e.target.value })}
          />
          {errors.name && (
            <p className="field-error" id={`name-${plan.id}-error`} role="alert">
              {errors.name}
            </p>
          )}
        </div>
      </div>

      {errors.form && (
        <p className="field-error" role="alert">
          {errors.form}
        </p>
      )}

      <div className="plan-edit-foot">
        <span className="plan-edit-duration mono">{label}</span>
        <span className={`plan-listed${active ? ' on' : ''}`}>{active ? '● Listed' : '○ Hidden'}</span>
      </div>

      <div className="plan-total mono">{rupiah(shownPrice)}</div>
    </div>
  );
}
