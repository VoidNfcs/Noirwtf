import { RATE_LIMIT_MAX, RATE_LIMIT_WINDOW_MS } from './config.js';

// In-memory sliding window: Map<ip, number[]> of request timestamps.
const hits = new Map();

function clientIp(req) {
  const forwarded = req.headers.get('x-forwarded-for');
  if (forwarded) return forwarded.split(',')[0].trim();
  return req.headers.get('x-real-ip') || 'unknown';
}

/**
 * Returns { limited: false } or { limited: true, retryAfterSec }.
 * Disabled when RATE_LIMIT_MAX is 0.
 */
export function checkRateLimit(req) {
  if (RATE_LIMIT_MAX <= 0) return { limited: false };

  const now = Date.now();
  const ip = clientIp(req);
  const windowStart = now - RATE_LIMIT_WINDOW_MS;

  const recent = (hits.get(ip) || []).filter((t) => t > windowStart);
  if (recent.length >= RATE_LIMIT_MAX) {
    const retryAfterSec = Math.max(1, Math.ceil((recent[0] + RATE_LIMIT_WINDOW_MS - now) / 1000));
    hits.set(ip, recent);
    return { limited: true, retryAfterSec };
  }

  recent.push(now);
  hits.set(ip, recent);

  // Keep the map from growing without bound on long-running processes.
  if (hits.size > 10_000) {
    for (const [key, list] of hits) {
      if (!list.some((t) => t > windowStart)) hits.delete(key);
    }
  }

  return { limited: false };
}

export function rateLimitEnabled() {
  return RATE_LIMIT_MAX > 0;
}
