import { resolve } from 'node:path';

// server/ root. Next.js runs from the project folder, so cwd is that root
// for both `next dev` and `next start`.
// turbopackIgnore: a bare resolve(process.cwd()) makes Turbopack trace the
// WHOLE project (incl. public/) into the server bundle — that would ship the
// 144 MB mod archive with the function and blow past deploy size limits.
const ROOT = resolve(/*turbopackIgnore: true*/ process.cwd());

// Next.js loads .env itself, so values are already on process.env.
// This helper only parses/validates them.
function intFromEnv(name, fallback) {
  const n = Number.parseInt(process.env[name] ?? '', 10);
  return Number.isFinite(n) ? n : fallback;
}

export const PORT = intFromEnv('PORT', 3000);
export const ADMIN_TOKEN = process.env.ADMIN_TOKEN || '';
export const KEY_PREFIX = (process.env.KEY_PREFIX || 'NOIR').toUpperCase();
export const DATABASE_URL = process.env.DATABASE_URL || '';
export const CORS_ORIGIN = process.env.CORS_ORIGIN || '';

// ── Payment gateway (Premku API Deposit) ─────────────────────────────────────
// Checkout uses Premku when PREMKU_API_KEY is set. Without a key the legacy
// mock QRIS flow stays active (used by local dev and the smoke test).
export const PREMKU_API_KEY = (process.env.PREMKU_API_KEY || '').trim();
export const PREMKU_ENABLED = PREMKU_API_KEY.length > 0;
export const PAYMENT_PROVIDER = PREMKU_ENABLED ? 'premku' : 'mock';
// Gateway base URL. Override only for tests (e.g. a local fake gateway).
export const PREMKU_API_BASE_URL = (
  process.env.PREMKU_API_BASE_URL || 'https://premku.com/api'
)
  .trim()
  .replace(/\/+$/, '');
// Minimum gap (ms) between Premku /pay_status calls for the same order.
// Absorbs reload bursts, multiple tabs and concurrent polls. 0 disables it.
function parseSyncInterval(raw) {
  if (raw === undefined || raw === null || raw === '') return 5000;
  const n = Number(raw);
  return Number.isFinite(n) && n >= 0 ? n : 5000;
}
export const PREMKU_SYNC_MIN_INTERVAL_MS = parseSyncInterval(process.env.PREMKU_SYNC_MIN_INTERVAL_MS);

// Rate limit for POST /api/v1/validate. 0 disables it.
export const RATE_LIMIT_MAX = intFromEnv('RATE_LIMIT_MAX', 0);
export const RATE_LIMIT_WINDOW_MS = intFromEnv('RATE_LIMIT_WINDOW_MS', 60_000);

// Set to 1 only behind a reverse proxy that overwrites X-Forwarded-For.
// Needed so trial-per-IP sees the real visitor address.
export const TRUST_PROXY = ['1', 'true'].includes((process.env.TRUST_PROXY || '').toLowerCase());

// Maximum number of bytes accepted in a JSON body.
export const BODY_LIMIT = 16 * 1024;

// Brute-force protection for /api/v1/admin/*: after this many failed token
// attempts from one IP within the window, further attempts get 429 until the
// window expires. 0 disables the limiter. In-memory, i.e. per server instance.
export const ADMIN_AUTH_MAX_FAILURES = intFromEnv('ADMIN_AUTH_MAX_FAILURES', 20);
export const ADMIN_AUTH_WINDOW_MS = intFromEnv('ADMIN_AUTH_WINDOW_MS', 15 * 60_000);

/** Project root (server/). Used to locate files under public/. */
export { ROOT };
