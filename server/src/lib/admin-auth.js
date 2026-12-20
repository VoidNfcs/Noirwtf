import { createHash, timingSafeEqual } from 'node:crypto';
import { ADMIN_AUTH_MAX_FAILURES, ADMIN_AUTH_WINDOW_MS, ADMIN_TOKEN } from './config.js';
import { fail, json } from './http.js';

const NO_STORE = { 'Cache-Control': 'no-store' };
const MAX_TOKEN_LENGTH = 4096;

function safeEqual(a, b) {
  // Hash both inputs first so the comparison is constant-time and does not
  // short-circuit on a length mismatch.
  const ah = createHash('sha256').update(String(a)).digest();
  const bh = createHash('sha256').update(String(b)).digest();
  return timingSafeEqual(ah, bh);
}

/** Caller IP used for the failed-attempt limiter (Vercel overwrites XFF). */
function clientIp(req) {
  const forwarded = req.headers.get('x-forwarded-for');
  if (forwarded) return forwarded.split(',')[0].trim() || 'unknown';
  return (req.headers.get('x-real-ip') || 'unknown').trim() || 'unknown';
}

// In-memory sliding window of failed token attempts per IP. Best-effort on
// serverless (per instance); the primary protection is a long random token.
const failures = new Map();

function prune(now) {
  const cutoff = now - ADMIN_AUTH_WINDOW_MS;
  for (const [ip, list] of failures) {
    const recent = list.filter((t) => t > cutoff);
    if (recent.length) failures.set(ip, recent);
    else failures.delete(ip);
  }
}

function recentFailures(ip, now) {
  const list = failures.get(ip) || [];
  const recent = list.filter((t) => t > now - ADMIN_AUTH_WINDOW_MS);
  if (recent.length) failures.set(ip, recent);
  else failures.delete(ip);
  return recent;
}

/**
 * Protects /api/v1/admin/*. The token can be sent as:
 *   x-admin-token: <token>
 * or
 *   Authorization: Bearer <token>
 *
 * Returns null when authorized, or a Response when the request is rejected.
 * Repeated failures from the same IP are throttled with 429 + Retry-After.
 */
export function requireAdmin(req) {
  if (!ADMIN_TOKEN) {
    return fail(503, 'admin_disabled', 'ADMIN_TOKEN is not configured on the server', NO_STORE);
  }

  const limited = ADMIN_AUTH_MAX_FAILURES > 0;
  const ip = clientIp(req);
  const now = Date.now();

  if (limited) {
    const recent = recentFailures(ip, now);
    if (recent.length >= ADMIN_AUTH_MAX_FAILURES) {
      const retryAfterSec = Math.max(1, Math.ceil((recent[0] + ADMIN_AUTH_WINDOW_MS - now) / 1000));
      return json(
        {
          success: false,
          code: 'rate_limited',
          message: `Too many failed admin token attempts. Try again in ${retryAfterSec}s`,
        },
        429,
        { ...NO_STORE, 'Retry-After': String(retryAfterSec) },
      );
    }
  }

  const header = req.headers.get('x-admin-token');
  const bearer = (req.headers.get('authorization') || '').replace(/^Bearer\s+/i, '');
  const provided = header || bearer || '';
  const ok =
    provided.length > 0 &&
    provided.length <= MAX_TOKEN_LENGTH &&
    safeEqual(provided, ADMIN_TOKEN);

  if (!ok) {
    if (limited) {
      const list = recentFailures(ip, now);
      list.push(now);
      failures.set(ip, list);
      if (failures.size > 5000) prune(now);
    }
    return fail(401, 'unauthorized', 'Invalid or missing admin token', NO_STORE);
  }

  if (limited) failures.delete(ip);
  return null;
}
