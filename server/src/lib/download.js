import { query } from './db.js';
import { normalizeKey } from './keys.js';
import { downloadFile } from './settings.js';
import { findPlan, planLabel } from './plans.js';

const TRIAL_HOURS = 1;

async function lookup(rawKey) {
  const key = normalizeKey(rawKey);
  if (!key) {
    return { error: { status: 400, body: { success: false, code: 'bad_request', message: 'key is required' } } };
  }

  const result = await query('SELECT * FROM keys WHERE "key" = $1', [key]);
  const row = result.rows[0];
  if (!row) {
    return { error: { status: 404, body: { success: false, code: 'invalid_key', message: 'Invalid serial key' } } };
  }
  if (row.banned) {
    return { error: { status: 403, body: { success: false, code: 'banned', message: 'This key has been revoked' } } };
  }
  if (row.expires_at && Date.parse(row.expires_at) <= Date.now()) {
    return { error: { status: 403, body: { success: false, code: 'expired', message: 'This key has expired' } } };
  }
  return { row };
}

/**
 * Checks whether `key` may download the mod:
 * exists, not banned, not expired. Trials and paid keys both count.
 */
export async function checkDownloadKey(rawKey) {
  const { row, error } = await lookup(rawKey);
  if (error) return error;
  return { status: 200, body: { success: true, file: await downloadFile() } };
}

/**
 * Read-only status for the download dialog. Never returns the HWID itself,
 * only whether the key has been bound to a PC.
 */
export async function inspectDownloadKey(rawKey) {
  const { row, error } = await lookup(rawKey);
  if (error) return error;

  const plan = row.plan_code ? await findPlanByCode(row.plan_code) : null;
  let duration = 'custom';
  if (row.plan_code === 'trial') duration = `${TRIAL_HOURS} jam (trial)`;
  else if (plan) duration = `${planLabel(plan)} (${plan.code})`;

  return {
    status: 200,
    body: {
      success: true,
      data: {
        key: row.key,
        status: 'active',
        duration,
        duration_label: plan ? planLabel(plan) : null,
        plan_code: row.plan_code || null,
        price_idr: row.price_idr ?? null,
        bound: !!row.hwid,
        first_used_at: row.first_used_at,
        expires_at: row.expires_at,
        file: await downloadFile(),
      },
    },
  };
}

async function findPlanByCode(code) {
  const result = await query('SELECT * FROM plans WHERE code = $1', [code]);
  const row = result.rows[0];
  return row ? await findPlan(row.id) : null;
}
