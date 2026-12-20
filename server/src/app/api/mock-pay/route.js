import { PAYMENT_PROVIDER } from '@/lib/config';
import { json, preflight, readJson, withErrors } from '@/lib/http';
import { getOrder, payOrder } from '@/lib/orders';
import { checkRateLimit } from '@/lib/rate-limit';

export const OPTIONS = withErrors(preflight);

// Reads one order (used by the /pay page and checkout modal to show QRIS + status).
export const GET = withErrors(async (req) => {
  const orderId = req.nextUrl.searchParams.get('order_id') || '';
  const result = await getOrder(orderId);
  return json(result.body, result.status);
});

// Mock payment confirmation: marks a mock order paid and issues its key.
// Disabled whenever the Premku gateway is active.
export const POST = withErrors(async (req) => {
  if (PAYMENT_PROVIDER !== 'mock') {
    return json(
      { success: false, code: 'mock_pay_disabled', message: 'Pembayaran mock dinonaktifkan karena gateway Premku aktif' },
      403,
    );
  }

  const limit = checkRateLimit(req);
  if (limit.limited) {
    return json(
      { success: false, code: 'rate_limited', message: 'Too many requests, try again later' },
      429,
      { 'Retry-After': String(limit.retryAfterSec) }
    );
  }

  const parsed = await readJson(req);
  if (!parsed.ok) return parsed.response;

  const result = await payOrder(parsed.data?.order_id);
  return json(result.body, result.status);
});
