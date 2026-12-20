import { ADMIN_TOKEN } from '@/lib/config';
import { json, preflight, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflight);

/**
 * GET /api/v1/admin/demo-token — convenience for local development only.
 * The "Paste Sample Token" button in the admin UI calls this; in a production
 * build it always answers 404 so the secret never leaves the server.
 */
export const GET = withErrors(async () => {
  if (process.env.NODE_ENV === 'production' || !ADMIN_TOKEN) {
    return json({ success: false, code: 'not_found', message: 'Not available' }, 404);
  }
  return json({ success: true, data: { token: ADMIN_TOKEN } });
});
