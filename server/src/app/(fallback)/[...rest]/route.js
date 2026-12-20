import { json, preflight, withErrors } from '@/lib/http';

// Catch-all for any path that is not a page or a real route handler.
// Lives in a route group so it does not collide with the "/" landing page.
// Kept on top-level paths only ("/admin/*", "/pay/*", …), leaving /api/*
// untouched so real API routes keep their own 404 handling.
const NOT_FOUND = { success: false, code: 'not_found', message: 'No route for this path' };

export const OPTIONS = withErrors(preflight);

const handler = withErrors(async (req) => {
  const path = new URL(req.url).pathname;
  return json({ ...NOT_FOUND, path }, 404);
});

export {
  handler as GET,
  handler as POST,
  handler as PUT,
  handler as PATCH,
  handler as DELETE,
  handler as HEAD,
};
