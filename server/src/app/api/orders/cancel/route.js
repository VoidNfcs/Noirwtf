import { json, preflight, readJson, withErrors } from '@/lib/http';
import { cancelOrder } from '@/lib/orders';
import { checkRateLimit } from '@/lib/rate-limit';

export const OPTIONS = withErrors(preflight);

// Buyer-initiated cancel from the checkout modal confirmation prompt.
// Premku orders call cancel_pay first; if the deposit was already paid the
// gateway refuses and cancelOrder settles the order as paid + issues its key.
export const POST = withErrors(async (req) => {
  const limit = checkRateLimit(req);
  if (limit.limited) {
    return json(
      { success: false, code: 'rate_limited', message: 'Too many requests, try again later' },
      429,
      { 'Retry-After': String(limit.retryAfterSec) },
    );
  }

  const parsed = await readJson(req);
  if (!parsed.ok) return parsed.response;

  const result = await cancelOrder(parsed.data?.order_id);
  return json(result.body, result.status);
});
