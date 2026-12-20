import { ADMIN_TOKEN, PAYMENT_PROVIDER } from '@/lib/config';
import { fail, json, preflight, withErrors } from '@/lib/http';
import { rateLimitEnabled } from '@/lib/rate-limit';

export const OPTIONS = withErrors(preflight);

export const GET = withErrors(async () =>
  json({
    success: true,
    status: 'ok',
    uptime: Math.round(process.uptime()),
    admin_enabled: Boolean(ADMIN_TOKEN),
    rate_limit: rateLimitEnabled(),
    payment_provider: PAYMENT_PROVIDER,
  }),
);

// Anything other than GET/OPTIONS on /health is a 404 JSON like before.
export const POST = withErrors(async () => fail(404, 'not_found', 'No route for POST /health'));
export const PUT = withErrors(async () => fail(404, 'not_found', 'No route for PUT /health'));
export const PATCH = withErrors(async () => fail(404, 'not_found', 'No route for PATCH /health'));
export const DELETE = withErrors(async () => fail(404, 'not_found', 'No route for DELETE /health'));
