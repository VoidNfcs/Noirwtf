import { isValidKeyFormat, normalizeKey } from './keys.js';
import {
  createKeys,
  deleteKey,
  findKey,
  listKeys,
  mapRow,
  updateByKey,
  updateFields,
} from './key-repo.js';

const MAX_DURATION_DAYS = 36_500; // 100 years

function parseDurationDays(value) {
  if (value === undefined || value === null || value === '') return null;
  if (typeof value === 'boolean') return undefined;
  const n = Number(value);
  if (!Number.isFinite(n) || n <= 0 || n > MAX_DURATION_DAYS) return undefined;
  return n;
}

const badDuration = () => ({
  status: 400,
  body: {
    success: false,
    code: 'bad_duration',
    message: `duration_days must be a positive number up to ${MAX_DURATION_DAYS} or null`,
  },
});

function expiryFromDays(days) {
  if (days == null) return null;
  return new Date(Date.now() + days * 86_400_000).toISOString();
}

function cleanNote(value) {
  if (typeof value !== 'string') return null;
  const note = value.trim().slice(0, 200);
  return note || null;
}

/** Returns the normalized key, or null after marking the response as 400. */
function checkKeyParam(key) {
  const normalized = normalizeKey(key);
  return isValidKeyFormat(normalized) ? normalized : null;
}

const badFormat = () => ({
  status: 400,
  body: { success: false, code: 'invalid_key_format', message: 'Invalid key format' },
});
const notFound = () => ({ status: 404, body: { success: false, code: 'not_found', message: 'Key not found' } });

/** GET /api/v1/admin/keys?q=&limit=&offset= */
export async function listKeysAction(query) {
  const limit = Math.min(Math.max(Number.parseInt(query.limit, 10) || 100, 1), 1000);
  const offset = Math.max(Number.parseInt(query.offset, 10) || 0, 0);
  const rawQ = typeof query.q === 'string' ? query.q.trim() : '';
  const q = rawQ ? `%${rawQ}%` : null;

  const { rows, total } = await listKeys({ q, limit, offset });
  return {
    status: 200,
    body: { success: true, total, count: rows.length, data: rows.map(mapRow) },
  };
}

/** POST /api/v1/admin/keys  { count=1, duration_days=null, note=null } */
export async function createKeysAction(body) {
  const count = body.count === undefined ? 1 : Number(body.count);
  if (!Number.isInteger(count) || count < 1 || count > 1000) {
    return {
      status: 400,
      body: { success: false, code: 'bad_count', message: 'count must be an integer between 1 and 1000' },
    };
  }

  const days = parseDurationDays(body.duration_days);
  if (days === undefined) return badDuration();

  const note = cleanNote(body.note);
  const expires_at = expiryFromDays(days);
  const keys = await createKeys({ count, note, expiresAt: expires_at });

  return {
    status: 201,
    body: { success: true, data: { count: keys.length, keys, expires_at, note } },
  };
}

/** GET /api/v1/admin/keys/:key */
export async function getKeyAction(key) {
  const normalized = checkKeyParam(key);
  if (!normalized) return badFormat();

  const row = await findKey(normalized);
  if (!row) return notFound();
  return { status: 200, body: { success: true, data: mapRow(row) } };
}

/** PATCH /api/v1/admin/keys/:key  { note?, duration_days?, banned? } */
export async function patchKeyAction(key, body) {
  const normalized = checkKeyParam(key);
  if (!normalized) return badFormat();

  const row = await findKey(normalized);
  if (!row) return notFound();

  const fields = [];
  const values = [];

  if (body.note !== undefined) {
    fields.push(`note = $${values.length + 1}`);
    values.push(cleanNote(body.note));
  }
  if (body.duration_days !== undefined) {
    const days = parseDurationDays(body.duration_days);
    if (days === undefined) return badDuration();
    fields.push(`expires_at = $${values.length + 1}`);
    values.push(expiryFromDays(days));
  }
  if (body.banned !== undefined) {
    fields.push(`banned = $${values.length + 1}`);
    values.push(body.banned ? 1 : 0);
  }

  if (!fields.length) {
    return {
      status: 400,
      body: { success: false, code: 'nothing_to_update', message: 'Provide note, duration_days or banned' },
    };
  }

  await updateFields(normalized, fields, values);
  return { status: 200, body: { success: true, data: mapRow(await findKey(normalized)) } };
}

/** POST /api/v1/admin/keys/:key/revoke */
export async function revokeKeyAction(key) {
  const normalized = checkKeyParam(key);
  if (!normalized) return badFormat();
  const info = await updateByKey(normalized, 'banned', 1);
  if (info.changes === 0) return notFound();
  return { status: 200, body: { success: true, data: mapRow(await findKey(normalized)) } };
}

/** POST /api/v1/admin/keys/:key/unrevoke */
export async function unrevokeKeyAction(key) {
  const normalized = checkKeyParam(key);
  if (!normalized) return badFormat();
  const info = await updateByKey(normalized, 'banned', 0);
  if (info.changes === 0) return notFound();
  return { status: 200, body: { success: true, data: mapRow(await findKey(normalized)) } };
}

/** POST /api/v1/admin/keys/:key/reset-hwid */
export async function resetHwidAction(key) {
  const normalized = checkKeyParam(key);
  if (!normalized) return badFormat();
  const info = await updateByKey(normalized, 'hwid', null);
  if (info.changes === 0) return notFound();
  return { status: 200, body: { success: true, data: mapRow(await findKey(normalized)) } };
}

/** DELETE /api/v1/admin/keys/:key */
export async function deleteKeyAction(key) {
  const normalized = checkKeyParam(key);
  if (!normalized) return badFormat();
  const info = await deleteKey(normalized);
  if (info.changes === 0) return notFound();
  return { status: 200, body: { success: true, message: 'Key deleted' } };
}
