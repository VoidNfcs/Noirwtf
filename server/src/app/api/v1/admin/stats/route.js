import { adminRoute } from '@/lib/admin-route';
import { adminStats } from '@/lib/stats';
import { preflightNoCors, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflightNoCors, { cors: false });

// GET /api/v1/admin/stats?recent=5
export const GET = adminRoute(async (_body, _params, req) =>
  adminStats({ recent: req.nextUrl.searchParams.get('recent') }),
);
