import { adminRoute } from '@/lib/admin-route';
import { listAllPlans, updatePlan } from '@/lib/plans';
import { preflightNoCors, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflightNoCors, { cors: false });

// GET /api/v1/admin/plans
export const GET = adminRoute(async () => ({ status: 200, body: { success: true, data: await listAllPlans() } }));

// PATCH /api/v1/admin/plans/:id  { name?, price_idr?, duration_days?, active?, sort? }
export const PATCH = adminRoute(async (body, params) => updatePlan(params.id, body), { method: 'PATCH' });
