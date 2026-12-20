import { query, getClient } from './db.js';
import { generateKey, normalizeKey } from './keys.js';

export function mapRow(row) {
  if (!row) return null;
  return {
    id: row.id,
    key: row.key,
    hwid: row.hwid,
    note: row.note,
    banned: !!row.banned,
    expires_at: row.expires_at,
    first_used_at: row.first_used_at,
    last_seen_at: row.last_seen_at,
    created_at: row.created_at,
    source: row.source || null,
    order_id: row.order_id || null,
    plan_code: row.plan_code || null,
    price_idr: row.price_idr ?? null,
  };
}

/** @returns {{ rows: object[], total: number }} */
export async function listKeys({ q, limit, offset }) {
  let rows, total;
  if (q) {
    const result = await query(
      `SELECT * FROM keys
        WHERE "key" LIKE $1 OR hwid LIKE $1 OR note LIKE $1
        ORDER BY id DESC LIMIT $2 OFFSET $3`,
      [q, limit, offset],
    );
    rows = result.rows;
    const countResult = await query(
      'SELECT COUNT(*) AS c FROM keys WHERE "key" LIKE $1 OR hwid LIKE $1 OR note LIKE $1',
      [q],
    );
    total = Number(countResult.rows[0].c);
  } else {
    const result = await query('SELECT * FROM keys ORDER BY id DESC LIMIT $1 OFFSET $2', [limit, offset]);
    rows = result.rows;
    const countResult = await query('SELECT COUNT(*) AS c FROM keys');
    total = Number(countResult.rows[0].c);
  }
  return { rows, total };
}

export async function findKey(key) {
  const result = await query('SELECT * FROM keys WHERE "key" = $1', [normalizeKey(key)]);
  return result.rows[0] ?? null;
}

export async function findKeyById(id) {
  const result = await query('SELECT * FROM keys WHERE id = $1', [id]);
  return result.rows[0] ?? null;
}

export async function keyExists(key) {
  const result = await query('SELECT 1 AS x FROM keys WHERE "key" = $1', [key]);
  return result.rows.length > 0;
}

/**
 * Inserts `count` fresh keys in one transaction.
 * @returns {string[]} created keys
 */
export async function createKeys({ count, note, expiresAt }) {
  const created = [];
  const client = await getClient();
  try {
    await client.query('BEGIN');
    for (let i = 0; i < count; i++) {
      let key;
      let attempts = 0;
      do {
        key = generateKey();
        attempts++;
        const check = await client.query('SELECT 1 AS x FROM keys WHERE "key" = $1', [key]);
        if (check.rows.length === 0) break;
      } while (attempts < 100);

      await client.query('INSERT INTO keys ("key", note, expires_at) VALUES ($1, $2, $3)', [key, note, expiresAt]);
      created.push(key);
    }
    await client.query('COMMIT');
  } catch (err) {
    await client.query('ROLLBACK');
    throw err;
  } finally {
    client.release();
  }
  return created;
}

/** @returns {{ changes: number }} */
export async function updateFields(key, fields, values) {
  const result = await query(
    `UPDATE keys SET ${fields.join(', ')} WHERE "key" = $${values.length + 1}`,
    [...values, normalizeKey(key)],
  );
  return { changes: result.rowCount };
}

/** @returns {{ changes: number }} */
export async function updateByKey(key, column, value) {
  const result = await query(
    `UPDATE keys SET ${column} = $1 WHERE "key" = $2`,
    [value, normalizeKey(key)],
  );
  return { changes: result.rowCount };
}

/** Binds a key to a HWID and stamps first/last seen in one statement. */
export async function bindKey(key, hwid, now) {
  const result = await query(
    `UPDATE keys
       SET hwid = $1,
           first_used_at = COALESCE(first_used_at, $2),
           last_seen_at = $2
     WHERE "key" = $3`,
    [hwid, now, normalizeKey(key)],
  );
  return { changes: result.rowCount };
}

/** @returns {{ changes: number }} */
export async function deleteKey(key) {
  const result = await query('DELETE FROM keys WHERE "key" = $1', [normalizeKey(key)]);
  return { changes: result.rowCount };
}

export async function selByHwid(hwid) {
  const result = await query('SELECT * FROM keys WHERE hwid = $1 LIMIT 1', [hwid]);
  return result.rows[0] ?? null;
}
