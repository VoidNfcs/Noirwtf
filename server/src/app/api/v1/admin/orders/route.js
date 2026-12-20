import { adminRoute } from '@/lib/admin-route';
import { listOrders } from '@/lib/orders';
import { preflightNoCors, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflightNoCors, { cors: false });

// GET /api/v1/admin/orders?status=&limit=&offset=
export const GET = adminRoute(async (_body, _params, req) =>
  listOrders({
    status: req.nextUrl.searchParams.get('status') || '',
    limit: Math.min(Math.max(Number.parseInt(req.nextUrl.searchParams.get('limit'), 10) || 100, 1), 1000),
    offset: Math.max(Number.parseInt(req.nextUrl.searchParams.get('offset'), 10) || 0, 0),
  }),
);
