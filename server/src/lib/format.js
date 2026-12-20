export function rupiah(n) {
  return 'Rp ' + Number(n || 0).toLocaleString('id-ID');
}

/**
 * Duration label for a plan object (or plain day count for legacy callers).
 * A plan with `minutes` is labelled in hours/minutes, otherwise in days.
 */
export function planLabel(planOrDays) {
  const plan = typeof planOrDays === 'object' && planOrDays !== null ? planOrDays : { duration_days: planOrDays };
  if (plan.minutes) {
    const m = Number(plan.minutes);
    if (m % 60 === 0) return m === 60 ? '1 jam' : `${m / 60} jam`;
    return `${m} menit`;
  }
  const n = Number(plan.duration_days);
  if (n === 1) return '1 hari';
  if (n === 7) return '1 minggu';
  if (n === 30) return '1 bulan';
  return `${n} hari`;
}

/** ISO timestamp → "13 Des 2026, 20:15" (Indonesian locale). */
export function fmtDateTime(iso) {
  if (!iso) return '—';
  const d = new Date(iso);
  if (Number.isNaN(d.getTime())) return String(iso);
  return d.toLocaleString('id-ID', {
    day: '2-digit',
    month: 'short',
    year: 'numeric',
    hour: '2-digit',
    minute: '2-digit',
  });
}

/** Whole seconds → "14:59". */
export function mmss(seconds) {
  const s = Math.max(0, Math.floor(seconds));
  return `${String(Math.floor(s / 60)).padStart(2, '0')}:${String(s % 60).padStart(2, '0')}`;
}

/** Stored file name → label shown on the download button.
 *  Accepts either a plain file name or an absolute off-site URL. */
export function downloadFileName(name) {
  if (!name) return 'file mod';
  if (/^https?:\/\//i.test(name)) {
    try {
      const segments = new URL(name).pathname.split('/').filter(Boolean);
      const last = segments[segments.length - 1];
      return (last && decodeURIComponent(last)) || 'file mod';
    } catch {
      return name;
    }
  }
  return name;
}

/** Bytes → "14.2 MB". */
export function fileSize(bytes) {
  if (!bytes && bytes !== 0) return '';
  const mb = bytes / (1024 * 1024);
  if (mb >= 1) return `${mb.toFixed(1)} MB`;
  return `${Math.max(1, Math.round(bytes / 1024))} KB`;
}
