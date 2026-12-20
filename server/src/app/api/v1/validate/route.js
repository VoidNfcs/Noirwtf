import { isValidHwid, isValidKeyFormat, normalizeKey } from '@/lib/keys';
import { fail, json, preflight, readJson, withErrors } from '@/lib/http';
import { checkRateLimit } from '@/lib/rate-limit';
import { bindKey, findKey, selByHwid, updateByKey } from '@/lib/key-repo';

export const OPTIONS = withErrors(preflight);

/**
 * POST /api/v1/validate
 * Body: { "key": "NOIR-XXXX-XXXX", "hwid": "<machine id>" }
 *
 * The first successful validation binds the key to the HWID.
 * Later calls from a different HWID are rejected.
 */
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

  const body = parsed.data || {};
  const rawKey = body.key;
  const rawHwid = body.hwid;

  if (typeof rawKey !== 'string' || typeof rawHwid !== 'string' || !rawKey || !rawHwid) {
    return fail(400, 'bad_request', 'key and hwid are required');
  }

  const key = normalizeKey(rawKey);
  const hwid = rawHwid.trim();

  if (!isValidKeyFormat(key)) {
    return json({ success: false, code: 'invalid_key', message: 'Invalid serial key' });
  }
  if (!isValidHwid(hwid)) {
    return fail(400, 'bad_hwid', 'Invalid HWID');
  }

  const row = await findKey(key);
  if (!row) {
    return json({ success: false, code: 'invalid_key', message: 'Invalid serial key' });
  }
  if (row.banned) {
    return fail(403, 'banned', 'This key has been revoked');
  }
  if (row.expires_at && Date.parse(row.expires_at) <= Date.now()) {
    return fail(403, 'expired', 'This key has expired');
  }

  const now = new Date().toISOString();

  if (!row.hwid) {
    // Refuse binding a second key to a machine that already has one.
    const other = await selByHwid(hwid);
    if (other && other.id !== row.id) {
      return fail(403, 'hwid_mismatch', 'This PC is already bound to another key');
    }
    await bindKey(key, hwid, now);
  } else if (row.hwid !== hwid) {
    return fail(403, 'hwid_mismatch', 'This key is bound to another PC');
  } else {
    await updateByKey(key, 'last_seen_at', now);
  }

  return json({
    success: true,
    message: 'OK',
    data: {
      key: row.key,
      hwid: row.hwid || hwid,
      expires_at: row.expires_at,
      first_used_at: row.first_used_at || now,
      last_seen_at: now,
    },
  });
});
