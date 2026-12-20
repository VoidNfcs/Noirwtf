import { BODY_LIMIT, CORS_ORIGIN, ROOT } from './config.js';

export { ROOT };

/** JSON response helper. Keeps every endpoint on the same shape. */
export function json(body, status = 200, extraHeaders = {}) {
  return Response.json(body, { status, headers: extraHeaders });
}

export function fail(status, code, message, headers = {}) {
  return json({ success: false, code, message }, status, headers);
}

/** CORS headers for the current request (empty object when disabled). */
export function corsHeaders(req) {
  if (!CORS_ORIGIN) return {};
  const allowed = CORS_ORIGIN.split(',').map((s) => s.trim()).filter(Boolean);
  const origin = req.headers.get('origin') || '';
  const headers = {};
  if (allowed.includes('*') || allowed.includes(origin)) {
    headers['Access-Control-Allow-Origin'] = allowed.includes('*') ? '*' : origin;
    headers['Vary'] = 'Origin';
    headers['Access-Control-Allow-Methods'] = 'GET,POST,PATCH,DELETE,OPTIONS';
    headers['Access-Control-Allow-Headers'] = 'Content-Type, Authorization, X-Admin-Token';
    headers['Access-Control-Max-Age'] = '600';
  }
  return headers;
}

/** Standard OPTIONS reply, used by every public route that supports CORS. */
export function preflight(req) {
  return new Response(null, { status: 204, headers: corsHeaders(req) });
}

/** OPTIONS reply for admin/private routes: no CORS headers at all. */
export function preflightNoCors() {
  return new Response(null, { status: 204 });
}

/**
 * Reads a JSON body with a size cap and consistent error shape.
 * Returns { ok: true, data } or { ok: false, response }.
 */
export async function readJson(req) {
  const raw = await req.text();
  const bytes = Buffer.byteLength(raw);
  if (bytes > BODY_LIMIT) {
    return { ok: false, response: fail(413, 'body_too_large', 'Request body is too large') };
  }
  if (!raw.trim()) return { ok: true, data: {} };
  try {
    return { ok: true, data: JSON.parse(raw) };
  } catch {
    return { ok: false, response: fail(400, 'invalid_json', 'Request body is not valid JSON') };
  }
}

/**
 * Wraps a handler so unexpected errors still return JSON, never HTML.
 * Admin routes pass `{ cors: false }` so the public CORS policy never exposes
 * /api/v1/admin/* to other origins.
 */
export function withErrors(handler, { cors = true } = {}) {
  return async (req, ctx) => {
    try {
      const res = await handler(req, ctx);
      // Merge CORS headers into every response when CORS is enabled.
      const extra = cors ? corsHeaders(req) : {};
      if (!Object.keys(extra).length) return res;
      const headers = new Headers(res.headers);
      for (const [k, v] of Object.entries(extra)) headers.set(k, v);
      return new Response(res.body, { status: res.status, statusText: res.statusText, headers });
    } catch (err) {
      console.error('[error]', err);
      return fail(
        500,
        'internal_error',
        'Internal server error',
        cors ? {} : { 'Cache-Control': 'no-store' },
      );
    }
  };
}
