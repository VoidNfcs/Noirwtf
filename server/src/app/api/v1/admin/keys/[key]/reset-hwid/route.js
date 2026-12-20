import { adminRoute } from '@/lib/admin-route';
import { resetHwidAction } from '@/lib/admin-api';
import { preflightNoCors, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflightNoCors, { cors: false });

// POST /api/v1/admin/keys/:key/reset-hwid
export const POST = adminRoute(async (_body, params) => resetHwidAction(params.key), { method: 'POST' });
