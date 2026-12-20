'use client';

/** Small iOS-style toggle (sr-only checkbox + styled track). */
export default function Toggle({
  checked,
  onChange,
  label,
  tone = 'violet',
  ariaLabel,
  id,
  disabled = false,
}) {
  return (
    <label className="toggle">
      <input
        id={id}
        type="checkbox"
        className="sr-only"
        checked={checked}
        disabled={disabled}
        aria-label={ariaLabel || undefined}
        onChange={(e) => onChange(e.target.checked)}
      />
      <span className={`toggle-track tone-${tone}`} aria-hidden="true" />
      {label && <span className="toggle-label">{label}</span>}
    </label>
  );
}
