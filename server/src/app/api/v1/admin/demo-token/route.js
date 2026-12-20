import { ADMIN_TOKEN } from '@/lib/config';
import { json, preflightNoCors, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflightNoCors, { cors: false });

/**
 * GET /api/v1/admin/demo-token — convenience for local development only.
 * The "Paste Sample Token" button in the admin UI calls this; in a production
 * build it always answers 404 so the secret never leaves the server.
 */
export const GET = withErrors(
  async () => {
    if (process.env.NODE_ENV === 'production' || !ADMIN_TOKEN) {
      return json(
        { success: false, code: 'not_found', message: 'Not available' },
        404,
        { 'Cache-Control': 'no-store' },
      );
    }
    return json({ success: true, data: { token: ADMIN_TOKEN } }, 200, {
      'Cache-Control': 'no-store',
    });
  },
  { cors: false },
);
