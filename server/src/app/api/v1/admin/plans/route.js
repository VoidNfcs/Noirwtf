import { adminRoute } from '@/lib/admin-route';
import { listAllPlans } from '@/lib/plans';
import { preflight, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflight);

// GET /api/v1/admin/plans
export const GET = adminRoute(async () => ({
  status: 200,
  body: { success: true, data: await listAllPlans() },
}));
