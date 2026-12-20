'use client';

/** Small iOS-style toggle (sr-only checkbox + styled track). */
export default function Toggle({ checked, onChange, label, tone = 'violet' }) {
  return (
    <label className="toggle">
      <input
        type="checkbox"
        className="sr-only"
        checked={checked}
        onChange={(e) => onChange(e.target.checked)}
      />
      <span className={`toggle-track tone-${tone}`} aria-hidden="true" />
      {label && <span className="toggle-label">{label}</span>}
    </label>
  );
}
