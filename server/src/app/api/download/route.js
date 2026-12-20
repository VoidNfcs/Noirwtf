import { checkDownloadKey } from '@/lib/download';
import { fail, preflight, withErrors } from '@/lib/http';
import { downloadFile } from '@/lib/settings';

export const OPTIONS = withErrors(preflight);

// Redirects to the mod file only when the key is valid, banned=false, not expired.
export const GET = withErrors(async (req) => {
  const key = req.nextUrl.searchParams.get('key') || '';
  const check = await checkDownloadKey(key);
  if (check.status !== 200) {
    return Response.json(check.body, { status: check.status });
  }
  const file = await downloadFile();
  // Absolute http(s) URL → the file is hosted off-site (e.g. a file too big
  // for this deployment), redirect there as-is.
  const isRemote = /^https?:\/\//i.test(file);
  // Relative Location keeps the same host/port the visitor used
  // (req.url may carry localhost while the page was opened via 127.0.0.1).
  const location = isRemote ? file : `/download/${encodeURIComponent(file)}`;
  return new Response(null, {
    status: 302,
    headers: { Location: location },
  });
});

export const POST = withErrors(async () =>
  fail(404, 'not_found', 'No route for POST /api/download')
);
