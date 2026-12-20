'use client';

import { planLabel, rupiah } from '@/lib/format';

/**
 * One editable price card. Edits stay in the parent draft until Save Changes;
 * the duration editor keeps the plan day-based or minute-based (never both).
 */
export default function PlanCard({ plan, draft, onChange }) {
  const name = draft.name ?? plan.name;
  const price = draft.price_idr ?? plan.price_idr;
  const active = draft.active ?? plan.active;
  const isMinutes = draft.duration_days === undefined ? !!plan.minutes : false;
  const duration = draft.duration_days ?? (plan.minutes ? plan.minutes / 1440 : plan.duration_days);
  const label = planLabel({
    minutes: isMinutes ? plan.minutes : undefined,
    duration_days: draft.duration_days ?? duration,
  });

  return (
    <div className="surface-card plan-edit">
      <div className="plan-edit-head">
        <div className="plan-edit-title">
          <span className="plan-edit-name">{name || plan.name}</span>
          <span className="plan-code-tag">code: {plan.code}</span>
        </div>
        <label className="toggle">
          <input
            type="checkbox"
            className="sr-only"
            checked={active}
            onChange={(e) => onChange({ active: e.target.checked })}
          />
          <span className="toggle-track tone-emerald" aria-hidden="true" />
        </label>
      </div>

      <div className="field">
        <label className="field-label" htmlFor={`price-${plan.id}`}>
          Harga (IDR)
        </label>
        <div className="price-input-wrap">
          <span className="price-prefix">Rp</span>
          <input
            id={`price-${plan.id}`}
            type="number"
            min="0"
            step="500"
            className="admin-input mono price-input"
            value={price}
            onChange={(e) => onChange({ price_idr: Number(e.target.value) })}
          />
        </div>
      </div>

      <div className="field-grid">
        <div className="field">
          <label className="field-label" htmlFor={`days-${plan.id}`}>
            Durasi (hari)
          </label>
          <input
            id={`days-${plan.id}`}
            type="number"
            min="0.05"
            step="0.5"
            className="admin-input mono"
            value={isMinutes ? '' : String(duration).replace('.', ',')}
            placeholder="—"
            onChange={(e) => {
              const raw = e.target.value.replace(',', '.');
              if (raw === '') return;
              const n = Number(raw);
              if (Number.isFinite(n) && n > 0) onChange({ duration_days: n });
            }}
          />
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
            onChange={(e) => onChange({ name: e.target.value })}
          />
        </div>
      </div>

      <div className="plan-edit-foot">
        <span className="plan-edit-duration mono">{label}</span>
        <span className={`plan-listed${active ? ' on' : ''}`}>{active ? '● Listed' : '○ Hidden'}</span>
      </div>

      <div className="plan-total mono">{rupiah(price)}</div>
    </div>
  );
}
