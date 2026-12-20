import { adminRoute } from '@/lib/admin-route';
import { revokeKeyAction } from '@/lib/admin-api';
import { preflight, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflight);

// POST /api/v1/admin/keys/:key/revoke
export const POST = adminRoute(async (_body, params) => revokeKeyAction(params.key), { method: 'POST' });
