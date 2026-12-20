'use client';

/**
 * Client-side helpers for the admin dashboard. Everything here works on the
 * rows already loaded from /api/v1/admin/*, so the KPI strip reflects the same
 * source of truth as the tables (no second endpoint, no mock numbers).
 */

/** ISO timestamp → "27 hari 14j" / "42 menit" / "Habis 2j lalu". */
export function countdown(iso, now) {
  if (!iso) return { text: 'Lifetime', tone: '' };
  const diff = Date.parse(iso) - now;
  if (Number.isNaN(diff)) return { text: '—', tone: '' };
  if (diff <= 0) {
    const ago = -diff;
    if (ago >= 86_400_000) return { text: `Habis ${Math.floor(ago / 86_400_000)}h lalu`, tone: 'muted' };
    if (ago >= 3_600_000) return { text: `Habis ${Math.floor(ago / 3_600_000)}j lalu`, tone: 'muted' };
    return { text: `Habis ${Math.max(1, Math.floor(ago / 60_000))}m lalu`, tone: 'muted' };
  }
  if (diff >= 86_400_000) {
    const days = Math.floor(diff / 86_400_000);
    const hours = Math.floor((diff % 86_400_000) / 3_600_000);
    return { text: `${days} hari ${String(hours).padStart(2, '0')}j`, tone: '' };
  }
  if (diff >= 3_600_000) {
    const hours = Math.floor(diff / 3_600_000);
    const mins = Math.floor((diff % 3_600_000) / 60_000);
    return { text: `${hours} jam ${String(mins).padStart(2, '0')}m`, tone: '' };
  }
  return { text: `${Math.max(1, Math.ceil(diff / 60_000))} menit`, tone: 'warn' };
}

/** Classifies a key row exactly like the table badges do. */
export function keyState(k, now) {
  if (k.banned) return 'REVOKED';
  if (k.expires_at && Date.parse(k.expires_at) <= now) return 'EXPIRED';
  if (k.source === 'trial' || k.plan_code === 'trial') return 'TRIAL';
  return 'ACTIVE';
}

/** Label for the "Plan / Duration" column, from the key's plan snapshot. */
export function planText(k) {
  if (k.source === 'trial' || k.plan_code === 'trial') return 'Trial (1 jam)';
  if (k.plan_code) return k.plan_code;
  return k.expires_at ? 'custom' : 'lifetime';
}

/** Aggregates the keys visible on the current page. */
export function summarizeKeys(rows, now) {
  const out = { total: rows.length, active: 0, trial: 0, expired: 0, revoked: 0, bound: 0 };
  for (const k of rows) {
    const state = keyState(k, now);
    if (state === 'ACTIVE') out.active++;
    else if (state === 'TRIAL') out.trial++;
    else if (state === 'EXPIRED') out.expired++;
    else out.revoked++;
    if (k.hwid) out.bound++;
  }
  return out;
}

/** Aggregates the order rows visible on the current page. */
export function summarizeOrders(orders) {
  const out = { total: orders.length, paid: 0, pending: 0, expired: 0, revenue: 0 };
  for (const o of orders) {
    if (o.status === 'paid') {
      out.paid++;
      out.revenue += Number(o.amount_idr) || 0;
    } else if (o.status === 'pending') out.pending++;
    else if (o.status === 'expired') out.expired++;
  }
  return out;
}
