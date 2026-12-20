import { checkRateLimit } from '@/lib/rate-limit';
import { fail, json, preflight, readJson, withErrors } from '@/lib/http';
import { issueTrial, clientIp } from '@/lib/trials';

export const OPTIONS = withErrors(preflight);

// Public endpoint: one 1h trial key per IP.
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

  const result = await issueTrial(clientIp(req));
  if (result.status !== 201) {
    return json(result.body, result.status);
  }
  return json(result.body, result.status);
});

export const GET = withErrors(async () => fail(404, 'not_found', 'No route for GET /api/trial'));
