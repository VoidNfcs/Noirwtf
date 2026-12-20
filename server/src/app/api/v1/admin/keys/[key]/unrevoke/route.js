import { adminRoute } from '@/lib/admin-route';
import { unrevokeKeyAction } from '@/lib/admin-api';
import { preflightNoCors, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflightNoCors, { cors: false });

// POST /api/v1/admin/keys/:key/unrevoke
export const POST = adminRoute(async (_body, params) => unrevokeKeyAction(params.key), { method: 'POST' });
