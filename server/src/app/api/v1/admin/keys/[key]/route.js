import { adminRoute } from '@/lib/admin-route';
import { deleteKeyAction, getKeyAction, patchKeyAction } from '@/lib/admin-api';
import { preflightNoCors, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflightNoCors, { cors: false });

// GET /api/v1/admin/keys/:key
export const GET = adminRoute(async (_body, params) => getKeyAction(params.key));

// PATCH /api/v1/admin/keys/:key  { note?, duration_days?, banned? }
export const PATCH = adminRoute(async (body, params) => patchKeyAction(params.key, body), { method: 'PATCH' });

// DELETE /api/v1/admin/keys/:key
export const DELETE = adminRoute(async (_body, params) => deleteKeyAction(params.key), { method: 'DELETE' });
