import { adminRoute } from '@/lib/admin-route';
import { resetHwidAction } from '@/lib/admin-api';
import { preflight, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflight);

// POST /api/v1/admin/keys/:key/reset-hwid
export const POST = adminRoute(async (_body, params) => resetHwidAction(params.key), { method: 'POST' });
