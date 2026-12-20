'use client';

/**
 * Client-side helpers for the admin dashboard tables. The KPI cards use the
 * server-side /admin/stats aggregates instead.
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

const PLAN_CODE_LABELS = {
  '1d': '1 hari',
  '7d': '1 minggu',
  '30d': '1 bulan',
};

function trialDurationLabel(k) {
  const start = Date.parse(k.created_at);
  const end = Date.parse(k.expires_at);
  if (!Number.isFinite(start) || !Number.isFinite(end) || end <= start) return 'Trial';
  const hours = (end - start) / 3_600_000;
  if (hours >= 1) return `Trial (${Number(hours.toFixed(2))} jam)`;
  return `Trial (${Math.max(1, Math.round(hours * 60))} menit)`;
}

/** Label for the "Plan / Duration" column, from the key's plan snapshot. */
export function planText(k) {
  if (k.source === 'trial' || k.plan_code === 'trial') return trialDurationLabel(k);
  if (k.plan_code) return PLAN_CODE_LABELS[k.plan_code] || k.plan_code;
  return k.expires_at ? 'custom' : 'lifetime';
}
