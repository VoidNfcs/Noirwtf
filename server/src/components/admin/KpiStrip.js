'use client';

import { rupiah } from '@/lib/format';

function Icon({ tone, children }) {
  return <span className={`kpi-icon tone-${tone}`}>{children}</span>;
}

function Card({ label, tone, icon, value, sub, subTone }) {
  return (
    <div className="surface-card surface-card-hover kpi-card">
      <div className="kpi-card-head">
        <span className="kpi-label">{label}</span>
        <Icon tone={tone}>{icon}</Icon>
      </div>
      <div>
        <div className="kpi-value">{value}</div>
        {sub && <div className={`kpi-sub${subTone ? ' ' + subTone : ''}`}>{sub}</div>}
      </div>
    </div>
  );
}

/**
 * The four KPI cards, fed by the server-side /admin/stats aggregates (whole
 * database, not just the currently loaded table page).
 */
export default function KpiStrip({ stats }) {
  const keys = stats?.keys;
  const today = stats?.orders_today;
  const orders = stats?.orders;
  const has = Boolean(keys && today && orders);
  const placeholder = stats === undefined ? 'Memuat statistik…' : 'Statistik belum tersedia';

  const pendingLabel = !has
    ? ''
    : orders.pending > 0
      ? `${orders.pending} pending konfirmasi`
      : 'Tidak ada order pending';

  return (
    <section aria-label="KPI Overview" className="kpi-grid">
      <Card
        label="Total Revenue"
        tone="emerald"
        icon={
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
            <path
              strokeLinecap="round"
              strokeLinejoin="round"
              d="M12 8c-1.657 0-3 .895-3 2s1.343 2 3 2 3 .895 3 2-1.343 2-3 2m0-8c1.11 0 2.08.402 2.599 1M12 8V7m0 1v8m0 0v1m0-1c-1.11 0-2.08-.402-2.599-1M21 12a9 9 0 11-18 0 9 9 0 0118 0z"
            />
          </svg>
        }
        value={has ? (orders.revenue_idr > 0 ? rupiah(orders.revenue_idr) : 'Rp 0') : '—'}
        sub={
          has
            ? today.revenue_idr > 0
              ? `+${rupiah(today.revenue_idr)} hari ini · ${today.paid} order`
              : orders.paid > 0
                ? `${orders.paid} order terbayar · belum ada hari ini`
                : 'Belum ada order terbayar'
            : placeholder
        }
        subTone={has && today.revenue_idr > 0 ? 'ok' : 'muted'}
      />

      <Card
        label="Active Keys"
        tone="violet"
        icon={
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
            <path
              strokeLinecap="round"
              strokeLinejoin="round"
              d="M15 7a2 2 0 012 2m4 0a6 6 0 01-7.743 5.743L11 17H9v2H7v2H4a1 1 0 01-1-1v-2.586a1 1 0 01.293-.707l5.964-5.964A6 6 0 1121 9z"
            />
          </svg>
        }
        value={has ? `${keys.active} active` : '—'}
        sub={has ? `${keys.total} key total · ${keys.unused} belum terpakai` : placeholder}
        subTone="violet"
      />

      <Card
        label="QRIS Orders"
        tone="cyan"
        icon={
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
            <path
              strokeLinecap="round"
              strokeLinejoin="round"
              d="M9 5H7a2 2 0 00-2 2v12a2 2 0 002 2h10a2 2 0 002-2V7a2 2 0 00-2-2h-2M9 5a2 2 0 002 2h2a2 2 0 002-2M9 5a2 2 0 012-2h2a2 2 0 012 2m-6 9l2 2 4-4"
            />
          </svg>
        }
        value={has ? `${today.paid} paid hari ini` : '—'}
        sub={has ? `${orders.total} order total · ${pendingLabel}` : placeholder}
        subTone={has && orders.pending > 0 ? 'warn' : 'muted'}
      />

      <Card
        label="HWID Locks"
        tone="amber"
        icon={
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
            <rect x="2" y="3" width="20" height="14" rx="2" ry="2" />
            <line x1="8" y1="21" x2="16" y2="21" />
            <line x1="12" y1="17" x2="12" y2="21" />
          </svg>
        }
        value={has ? `${keys.bound} bound PCs` : '—'}
        sub={
          has
            ? `${Math.max(0, keys.active - keys.bound)} key aktif belum terikat · ${keys.trial_active} trial aktif`
            : placeholder
        }
        subTone="muted"
      />
    </section>
  );
}
