'use client';

import { useRef } from 'react';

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
export default function AdminTabs({ tab, onChange, counts, syncedAt }) {
  const listRef = useRef(null);

  function onKeyDown(e) {
    const idx = TABS.findIndex((t) => t.id === tab);
    if (idx < 0) return;
    let next = null;
    if (e.key === 'ArrowRight') next = (idx + 1) % TABS.length;
    else if (e.key === 'ArrowLeft') next = (idx - 1 + TABS.length) % TABS.length;
    else if (e.key === 'Home') next = 0;
    else if (e.key === 'End') next = TABS.length - 1;
    if (next === null) return;
    e.preventDefault();
    const nextId = TABS[next].id;
    onChange(nextId);
    listRef.current?.querySelector(`#tab-${nextId}`)?.focus();
  }

  const syncLabel = syncedAt
    ? `PostgreSQL · sinkron ${new Date(syncedAt).toLocaleTimeString('id-ID', {
        hour: '2-digit',
        minute: '2-digit',
        second: '2-digit',
      })}`
    : 'PostgreSQL · memuat…';

  return (
    <div className="admin-tabs-row">
      <div
        className="segmented"
        role="tablist"
        aria-label="Admin sections"
        ref={listRef}
        onKeyDown={onKeyDown}
      >
        {TABS.map((t) => (
          <button
            key={t.id}
            type="button"
            role="tab"
            id={`tab-${t.id}`}
            aria-selected={tab === t.id}
            aria-controls={`panel-${t.id}`}
            tabIndex={tab === t.id ? 0 : -1}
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
        <span>{syncLabel}</span>
      </div>
    </div>
  );
}
