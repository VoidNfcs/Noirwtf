import { PREMKU_API_BASE_URL, PREMKU_API_KEY, PREMKU_ENABLED } from './config.js';

// Premku API Deposit: https://premku.com/app/docs#create_deposit
// We create one deposit per store order. The payer scans the returned QRIS
// and pays `total_bayar` (plan price + Premku's unique code). Payment status is
// confirmed by polling /api/pay_status — there is no deposit webhook documented.

const REQUEST_TIMEOUT_MS = 15_000;

export class PremkuError extends Error {
  constructor(message, status = 502) {
    super(message);
    this.name = 'PremkuError';
    this.status = status;
  }
}

export { PREMKU_ENABLED };

function requireConfig() {
  if (!PREMKU_ENABLED) throw new PremkuError('Premku belum dikonfigurasi');
}

async function premkuPost(endpoint, body) {
  requireConfig();
  let res;
  try {
    res = await fetch(`${PREMKU_API_BASE_URL}/${endpoint}`, {
      method: 'POST',
      headers: { 'content-type': 'application/json', accept: 'application/json' },
      body: JSON.stringify({ ...body, api_key: PREMKU_API_KEY }),
      signal: AbortSignal.timeout(REQUEST_TIMEOUT_MS),
      cache: 'no-store',
    });
  } catch (err) {
    const timeout = err?.name === 'TimeoutError' || err?.name === 'AbortError';
    throw new PremkuError(
      timeout ? 'Gateway pembayaran timeout' : 'Tidak bisa menghubungi gateway pembayaran',
    );
  }

  let payload;
  try {
    payload = await res.json();
  } catch {
    throw new PremkuError(`Respons gateway tidak valid (HTTP ${res.status})`);
  }

  if (!payload || typeof payload !== 'object') {
    throw new PremkuError(`Respons gateway tidak valid (HTTP ${res.status})`);
  }
  if (!res.ok && payload.success !== false) {
    throw new PremkuError(payload.message || `Gateway error (HTTP ${res.status})`);
  }
  return payload;
}

function normalizeQrImage(value) {
  if (!value) return null;
  const s = String(value).trim();
  if (!s) return null;
  if (s.startsWith('data:')) return s;
  if (/^https?:\/\//i.test(s)) return s;
  return `data:image/png;base64,${s}`;
}

function toAmount(value) {
  const n = Number(value);
  return Number.isFinite(n) && n > 0 ? Math.round(n) : 0;
}

/** Creates a deposit and returns the QRIS data needed by the store. */
export async function createPremkuDeposit(amount) {
  const requested = toAmount(amount);
  if (!requested) throw new PremkuError('Nominal pembayaran tidak valid', 400);

  const payload = await premkuPost('pay', { amount: requested });
  if (!payload.success) {
    throw new PremkuError(payload.message || 'Gagal membuat permintaan deposit');
  }
  const data = payload.data || {};
  const invoice = data.invoice ? String(data.invoice) : '';
  const totalBayar = toAmount(data.total_bayar) || requested;
  const qrImage = normalizeQrImage(data.qr_image);
  if (!invoice || !qrImage) {
    throw new PremkuError('Gateway tidak mengembalikan data QRIS yang lengkap');
  }

  return {
    invoice,
    amountReq: toAmount(data.amount_req) || requested,
    kodeUnik: Number.isFinite(Number(data.kode_unik)) ? Number(data.kode_unik) : 0,
    totalBayar,
    qrImage,
    qrRaw: data.qr_raw ? String(data.qr_raw) : null,
    expiredIn: data.expired_in ? String(data.expired_in) : null,
  };
}

/** Normalizes the various status strings a gateway might return. */
export function normalizePremkuStatus(value) {
  const s = String(value || '').trim().toLowerCase();
  if (!s) return null;
  if (
    ['success', 'sukses', 'paid', 'settlement', 'settled', 'completed', 'complete', 'done', 'lunas', 'berhasil'].includes(s)
  ) {
    return 'paid';
  }
  if (['expired', 'expire', 'kadaluarsa', 'timeout'].includes(s)) return 'expired';
  if (['canceled', 'cancelled', 'cancel', 'batal', 'failed', 'fail', 'gagal'].includes(s)) {
    return 'canceled';
  }
  if (['pending', 'waiting', 'unpaid', 'process', 'processing', 'menunggu'].includes(s)) {
    return 'pending';
  }
  return null;
}

function statusFromMessage(message) {
  const msg = String(message || '').toLowerCase();
  if (!msg) return null;
  if (/(pending|menunggu|belum dibayar|unpaid)/.test(msg)) return 'pending';
  if (/(expired|kadaluarsa)/.test(msg)) return 'expired';
  if (/(cancel|batal|gagal|failed)/.test(msg)) return 'canceled';
  if (/(sukses|berhasil|paid|lunas|settlement)/.test(msg)) return 'paid';
  return null;
}

/** Checks a deposit's status: 'pending' | 'paid' | 'expired' | 'canceled'. */
export async function getPremkuDepositStatus(invoice) {
  if (!invoice) throw new PremkuError('Invoice deposit tidak ditemukan', 400);
  const payload = await premkuPost('pay_status', { invoice: String(invoice) });
  const data = payload.data || {};
  if (payload.success === false) {
    // Only trust an explicit status field here. Failure messages like
    // "Gagal mengecek status" must never be mistaken for a canceled deposit.
    const explicit = normalizePremkuStatus(data.status) || normalizePremkuStatus(payload.status);
    if (explicit) return explicit;
    throw new PremkuError(payload.message || 'Gagal mengecek status deposit');
  }

  const status =
    normalizePremkuStatus(data.status) ||
    normalizePremkuStatus(payload.status) ||
    statusFromMessage(payload.message) ||
    statusFromMessage(payload.status);
  if (status) return status;
  // A successful response without an explicit terminal status is still pending.
  return 'pending';
}

/**
 * Cancels a pending deposit. Returns { ok, message } — `ok: false` means the
 * gateway refused (for example because it was already paid or expired).
 */
export async function cancelPremkuDeposit(invoice) {
  if (!invoice) throw new PremkuError('Invoice deposit tidak ditemukan', 400);
  const payload = await premkuPost('cancel_pay', { invoice: String(invoice) });
  if (payload.success) return { ok: true, message: payload.message || '' };
  return { ok: false, message: payload.message || 'Gagal membatalkan deposit' };
}
