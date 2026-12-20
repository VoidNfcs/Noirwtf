import { adminRoute } from '@/lib/admin-route';
import { cancelOrder, getOrder } from '@/lib/orders';
import { preflightNoCors, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflightNoCors, { cors: false });

// GET /api/v1/admin/orders/:id
export const GET = adminRoute(async (_body, params) => getOrder(params.id));

// DELETE /api/v1/admin/orders/:id — cancel a pending order only.
export const DELETE = adminRoute(async (_body, params) => cancelOrder(params.id), {
  method: 'DELETE',
  withBody: false,
});
