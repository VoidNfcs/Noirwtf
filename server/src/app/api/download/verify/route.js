import { statSync } from 'node:fs';
import { join } from 'node:path';
import { inspectDownloadKey } from '@/lib/download';
import { checkRateLimit } from '@/lib/rate-limit';
import { ROOT, fail, json, preflight, readJson, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflight);

function fileSize(name) {
  // Off-site file (absolute URL): the size lives on the other host, skip it.
  if (/^https?:\/\//i.test(name)) return null;
  try {
    return statSync(join(ROOT, 'public', 'download', name)).size;
  } catch {
    return null;
  }
}

// Public, read-only: used by the download dialog to show key status.
export const POST = withErrors(async (req) => {
  const limit = checkRateLimit(req);
  if (limit.limited) {
    return json(
      { success: false, code: 'rate_limited', message: 'Too many requests, try again later' },
      429,
      { 'Retry-After': String(limit.retryAfterSec) },
    );
  }

  const parsed = await readJson(req);
  if (!parsed.ok) return parsed.response;

  const result = await inspectDownloadKey(parsed.data?.key);
  if (result.status === 200) {
    result.body.data.file_size = fileSize(result.body.data.file);
  }
  return json(result.body, result.status);
});

export const GET = withErrors(async () => fail(404, 'not_found', 'No route for GET /api/download/verify'));
