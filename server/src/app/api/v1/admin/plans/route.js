import { adminRoute } from '@/lib/admin-route';
import { listAllPlans } from '@/lib/plans';
import { preflightNoCors, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflightNoCors, { cors: false });

// GET /api/v1/admin/plans
export const GET = adminRoute(async () => ({
  status: 200,
  body: { success: true, data: await listAllPlans() },
}));
