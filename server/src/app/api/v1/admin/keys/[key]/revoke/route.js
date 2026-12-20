import { adminRoute } from '@/lib/admin-route';
import { revokeKeyAction } from '@/lib/admin-api';
import { preflightNoCors, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflightNoCors, { cors: false });

// POST /api/v1/admin/keys/:key/revoke
export const POST = adminRoute(async (_body, params) => revokeKeyAction(params.key), { method: 'POST' });
