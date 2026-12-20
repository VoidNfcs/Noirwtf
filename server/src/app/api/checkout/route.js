import { json, preflight, readJson, withErrors } from '@/lib/http';
import { createOrder } from '@/lib/orders';
import { checkRateLimit } from '@/lib/rate-limit';
import { clientIp } from '@/lib/trials';

export const OPTIONS = withErrors(preflight);

// Public endpoint: creates a pending mock QRIS order for a plan.
export const POST = withErrors(async (req) => {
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

  const result = await createOrder({
    planId: parsed.data?.plan_id,
    ip: clientIp(req),
  });
  return json(result.body, result.status);
});
