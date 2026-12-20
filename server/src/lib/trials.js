import { query, getClient } from './db.js';
import { generateKey } from './keys.js';
import { trialHours } from './settings.js';
import { TRUST_PROXY } from './config.js';

// Marker stored on trial keys so the download check can label them.
const TRIAL_PLAN_CODE = 'trial';

/** Public IP of the caller. Uses X-Forwarded-For only when TRUST_PROXY is on. */
export function clientIp(req) {
  const forwarded = TRUST_PROXY ? req.headers.get('x-forwarded-for') : '';
  const raw = forwarded ? forwarded.split(',')[0].trim() : req.headers.get('x-real-ip') || '';

  let ip = (raw || 'unknown').trim();
  if (ip.startsWith('::ffff:')) ip = ip.slice(7); // IPv4-mapped IPv6
  if (ip === '::1') ip = '127.0.0.1';
  return ip;
}

/**
 * Issues the one trial key allowed per IP.
 * Returns { status, body } — 409 when this IP already used its trial.
 */
export async function issueTrial(ip) {
  const hours = await trialHours();
  if (!(hours > 0)) {
    return {
      status: 403,
      body: {
        success: false,
        code: 'trial_disabled',
        message: 'Free trial is currently disabled',
      },
    };
  }

  const prevResult = await query('SELECT * FROM trials WHERE ip = $1', [ip]);
  if (prevResult.rows[0]) {
    return {
      status: 409,
      body: {
        success: false,
        code: 'trial_used',
        message: 'This network has already used its free trial',
      },
    };
  }

  const client = await getClient();
  try {
    await client.query('BEGIN');

    // Re-check inside the transaction to win races between parallel requests.
    const recheck = await client.query('SELECT * FROM trials WHERE ip = $1', [ip]);
    if (recheck.rows[0]) {
      await client.query('ROLLBACK');
      return {
        status: 409,
        body: {
          success: false,
          code: 'trial_used',
          message: 'This network has already used its free trial',
        },
      };
    }

    let key;
    let attempts = 0;
    do {
      key = generateKey();
      attempts++;
      const check = await client.query('SELECT 1 AS x FROM keys WHERE "key" = $1', [key]);
      if (check.rows.length === 0) break;
    } while (attempts < 100);

    const expiresAt = new Date(Date.now() + hours * 3_600_000).toISOString();

    await client.query(
      `INSERT INTO keys ("key", note, expires_at, source, trial_ip, plan_code)
       VALUES ($1, 'trial', $2, 'trial', $3, $4)`,
      [key, expiresAt, ip, TRIAL_PLAN_CODE],
    );

    const idResult = await client.query('SELECT id FROM keys WHERE "key" = $1', [key]);
    const keyId = idResult.rows[0].id;
    await client.query('INSERT INTO trials (ip, key_id) VALUES ($1, $2)', [ip, keyId]);
    await client.query('COMMIT');

    return {
      status: 201,
      body: {
        success: true,
        data: { key, expires_at: expiresAt, trial_hours: hours },
      },
    };
  } catch (err) {
    try {
      await client.query('ROLLBACK');
    } catch {
      // already rolled back
    }
    throw err;
  } finally {
    client.release();
  }
}
