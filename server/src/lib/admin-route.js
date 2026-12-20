import { requireAdmin } from './admin-auth.js';
import { json, readJson, withErrors } from './http.js';

const NO_STORE = { 'Cache-Control': 'no-store' };

function jsonNoStore(body, status = 200) {
  return json(body, status, NO_STORE);
}

/** Keeps error replies from readJson on the same no-store policy. */
function noStore(res) {
  if (res.headers.get('cache-control')?.includes('no-store')) return res;
  const headers = new Headers(res.headers);
  headers.set('Cache-Control', 'no-store');
  return new Response(res.body, { status: res.status, statusText: res.statusText, headers });
}

/**
 * Route Handler factory for /api/v1/admin/*:
 *   1. reject when ADMIN_TOKEN is missing / wrong (or throttled)
 *   2. read the JSON body as a plain object (non-GET only)
 *   3. delegate to an action returning { status, body }
 *
 * `action(body, ctx, req)` receives the parsed body, the awaited route params
 * and the raw request. Every admin response is `Cache-Control: no-store` and
 * never carries the public CORS headers.
 */
export function adminRoute(action, { method = 'GET', withBody = true } = {}) {
  return withErrors(
    async (req, ctx) => {
      const denied = requireAdmin(req);
      if (denied) return denied;

      let body = {};
      if (method !== 'GET' && withBody) {
        const parsed = await readJson(req);
        if (!parsed.ok) return noStore(parsed.response);
        const data = parsed.data;
        if (data === null || typeof data !== 'object' || Array.isArray(data)) {
          return jsonNoStore(
            { success: false, code: 'invalid_body', message: 'Request body must be a JSON object' },
            400,
          );
        }
        body = data;
      }

      const params = ctx?.params ? await ctx.params : {};
      const result = await action(body, params, req);
      return jsonNoStore(result.body, result.status);
    },
    { cors: false },
  );
}
