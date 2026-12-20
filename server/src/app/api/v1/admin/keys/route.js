import { adminRoute } from '@/lib/admin-route';
import { createKeysAction, listKeysAction } from '@/lib/admin-api';
import { preflightNoCors, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflightNoCors, { cors: false });

// GET /api/v1/admin/keys?q=&limit=&offset=
export const GET = adminRoute(async (_body, _params, req) =>
  listKeysAction({
    q: req.nextUrl.searchParams.get('q') ?? undefined,
    limit: req.nextUrl.searchParams.get('limit') ?? undefined,
    offset: req.nextUrl.searchParams.get('offset') ?? undefined,
  }),
);

// POST /api/v1/admin/keys  { count=1, duration_days=null, note=null }
export const POST = adminRoute((body) => createKeysAction(body), { method: 'POST' });
