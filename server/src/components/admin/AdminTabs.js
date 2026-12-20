'use client';

const TABS = [
  { id: 'keys', label: 'Keys', badge: 'keyCount' },
  { id: 'orders', label: 'Orders', badge: 'orderCount' },
  { id: 'prices', label: 'Prices' },
  { id: 'settings', label: 'Settings' },
];

/**
 * Workspace navigation + the "synced" indicator. Counts come from the API
 * totals (`counts`), so the badges change as keys/orders are added.
 */
export default function AdminTabs({ tab, onChange, counts }) {
  return (
    <div className="admin-tabs-row">
      <div className="segmented" role="tablist" aria-label="Admin sections">
        {TABS.map((t) => (
          <button
            key={t.id}
            type="button"
            role="tab"
            aria-selected={tab === t.id}
            className={`segmented-btn${tab === t.id ? ' active' : ''}`}
            onClick={() => onChange(t.id)}
          >
            <span>{t.label}</span>
            {t.badge && counts[t.badge] != null && (
              <span className="segmented-badge">{counts[t.badge]}</span>
            )}
          </button>
        ))}
      </div>

      <div className="tab-sync">
        <span className="hero-dot" />
        <span>PostgreSQL · synced just now</span>
      </div>
    </div>
  );
}
