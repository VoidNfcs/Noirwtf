import { requireAdmin } from './admin-auth.js';
import { json, readJson, withErrors } from './http.js';

/**
 * Route Handler factory for /api/v1/admin/*:
 *   1. reject when ADMIN_TOKEN is missing / wrong
 *   2. read the JSON body (PATCH/POST only)
 *   3. delegate to an action returning { status, body }
 *
 * `action(body, ctx, req)` receives the parsed body, the awaited route params
 * and the raw request.
 */
export function adminRoute(action, { method = 'GET', withBody = true } = {}) {
  return withErrors(async (req, ctx) => {
    const denied = requireAdmin(req);
    if (denied) return denied;

    let body = {};
    if (method !== 'GET' && withBody) {
      const parsed = await readJson(req);
      if (!parsed.ok) return parsed.response;
      body = parsed.data || {};
    }

    const params = ctx?.params ? await ctx.params : {};
    const result = await action(body, params, req);
    return json(result.body, result.status);
  });
}
