'use client';

/** Formats an ISO timestamp, or '—' when absent / invalid. */
export function fmt(iso) {
  if (!iso) return '—';
  const d = new Date(iso);
  if (Number.isNaN(d.getTime())) return String(iso);
  return d.toLocaleString();
}

/** Status badge for a key row. */
export function keyStatus(k) {
  if (k.banned) return { cls: 'revoked', label: 'revoked' };
  if (k.expires_at && Date.parse(k.expires_at) <= Date.now()) return { cls: 'expired', label: 'expired' };
  if (k.hwid) return { cls: 'bound', label: 'bound' };
  return { cls: 'unused', label: 'unused' };
}
