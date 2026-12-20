'use client';

/**
 * Status filter pills. `options` is [{ id, label }]; the active one is white so
 * it reads as a segmented control, like the mockup.
 */
export default function FilterPills({ options, value, onChange, label }) {
  return (
    <div className="filter-pills" role="group" aria-label={label || 'Filter status'}>
      {options.map((o) => (
        <button
          key={o.id}
          type="button"
          className={`filter-pill${value === o.id ? ' active' : ''}`}
          aria-pressed={value === o.id}
          onClick={() => onChange(o.id)}
        >
          {o.label}
        </button>
      ))}
    </div>
  );
}
