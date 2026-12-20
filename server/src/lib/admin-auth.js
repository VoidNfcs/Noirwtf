import { timingSafeEqual } from 'node:crypto';
import { ADMIN_TOKEN } from './config.js';
import { fail } from './http.js';

function safeEqual(a, b) {
  const ab = Buffer.from(String(a));
  const bb = Buffer.from(String(b));
  if (ab.length !== bb.length) return false;
  return timingSafeEqual(ab, bb);
}

/**
 * Protects /api/v1/admin/*. The token can be sent as:
 *   x-admin-token: <token>
 * or
 *   Authorization: Bearer <token>
 *
 * Returns null when authorized, or a Response when the request is rejected.
 */
export function requireAdmin(req) {
  if (!ADMIN_TOKEN) {
    return fail(503, 'admin_disabled', 'ADMIN_TOKEN is not configured on the server');
  }

  const header = req.headers.get('x-admin-token');
  const bearer = (req.headers.get('authorization') || '').replace(/^Bearer\s+/i, '');
  const provided = header || bearer || '';

  if (!provided || !safeEqual(provided, ADMIN_TOKEN)) {
    return fail(401, 'unauthorized', 'Invalid or missing admin token');
  }

  return null;
}
