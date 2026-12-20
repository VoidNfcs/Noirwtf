import { randomBytes } from 'node:crypto';
import { query, getClient } from './db.js';
import { findPlan } from './plans.js';
import { generateKey } from './keys.js';
import { PREMKU_ENABLED, PREMKU_SYNC_MIN_INTERVAL_MS } from './config.js';
import {
  cancelPremkuDeposit,
  createPremkuDeposit,
  getPremkuDepositStatus,
} from './premku.js';

// Pending mock orders die after this many milliseconds. Premku orders follow
// the gateway's status instead, because the gateway QRIS has its own expiry.
export const ORDER_TTL_MS = 15 * 60 * 1000;

/** "NR-YYMMDD-XXXXXXXX" — easy to read over chat / support. */
function newOrderId() {
  const d = new Date();
  const stamp =
    String(d.getFullYear()).slice(2) +
    String(d.getMonth() + 1).padStart(2, '0') +
    String(d.getDate()).padStart(2, '0');
  return `NR-${stamp}-${randomBytes(4).toString('hex').toUpperCase()}`;
}

/**
 * Mock QRIS payload: the gateway would return real EMVCo data here.
 * The payload is opaque to the client — the page just renders a placeholder QR.
 */
function mockQrisPayload(orderId, amountIdr) {
  return `00020101021226${String(orderId).length}${orderId}5303360540${amountIdr}5802ID6304MOCK`;
}

function providerOf(row) {
  return row.payment_provider === 'premku' ? 'premku' : 'mock';
}

export function mapOrder(row, { includeQr = false } = {}) {
  if (!row) return null;
  const provider = providerOf(row);
  const isMock = provider === 'mock';
  return {
    order_id: row.order_id,
    plan_id: row.plan_id,
    amount_idr: row.amount_idr,
    duration_days: row.duration_days,
    status: row.status,
    provider,
    qris_payload: isMock ? row.qris_payload : null,
    payment_total: row.payment_total ?? row.amount_idr,
    premku_invoice: provider === 'premku' ? row.premku_invoice || null : null,
    ...(includeQr && provider === 'premku' && row.status === 'pending' && row.qr_image
      ? { qr_image: row.qr_image }
      : {}),
    created_at: row.created_at,
    paid_at: row.paid_at,
    canceled_at: row.canceled_at,
    expires_in: isMock
      ? Math.max(
          0,
          Math.ceil((Date.parse(row.created_at) + ORDER_TTL_MS - Date.now()) / 1000),
        )
      : null,
  };
}

/**
 * Creates a pending order. Uses Premku API Deposit when PREMKU_API_KEY is set,
 * otherwise the legacy mock QRIS order.
 * Returns { status, body }.
 */
export async function createOrder({ planId, ip }) {
  const plan = await findPlan(planId);
  if (!plan || !plan.active) {
    return { status: 400, body: { success: false, code: 'bad_plan', message: 'Unknown or inactive plan' } };
  }

  const orderId = newOrderId();

  if (PREMKU_ENABLED) {
    let deposit;
    try {
      deposit = await createPremkuDeposit(plan.price_idr);
    } catch (err) {
      return {
        status: 502,
        body: {
          success: false,
          code: 'payment_gateway_error',
          message: err.message || 'Gagal membuat pembayaran QRIS',
        },
      };
    }

    try {
      await query(
        `INSERT INTO orders (order_id, plan_id, amount_idr, duration_days, status, qris_payload,
                             qr_image, payment_provider, payment_total, premku_invoice, ip)
         VALUES ($1, $2, $3, $4, 'pending', $5, $6, 'premku', $7, $8, $9)`,
        [
          orderId,
          plan.id,
          plan.price_idr,
          plan.duration_days,
          deposit.qrRaw,
          deposit.qrImage,
          deposit.totalBayar,
          deposit.invoice,
          ip,
        ],
      );
    } catch (err) {
      // Do not leave an orphan deposit at the gateway if the insert failed.
      try {
        await cancelPremkuDeposit(deposit.invoice);
      } catch {
        // best effort
      }
      throw err;
    }

    const result = await query('SELECT * FROM orders WHERE order_id = $1', [orderId]);
    return {
      status: 201,
      body: {
        success: true,
        data: {
          ...mapOrder(result.rows[0], { includeQr: true }),
          plan,
        },
      },
    };
  }

  const qris = mockQrisPayload(orderId, plan.price_idr);
  await query(
    `INSERT INTO orders (order_id, plan_id, amount_idr, duration_days, status, qris_payload,
                         payment_provider, payment_total, ip)
     VALUES ($1, $2, $3, $4, 'pending', $5, 'mock', $6, $7)`,
    [orderId, plan.id, plan.price_idr, plan.duration_days, qris, plan.price_idr, ip],
  );

  const result = await query('SELECT * FROM orders WHERE order_id = $1', [orderId]);
  return {
    status: 201,
    body: {
      success: true,
      data: {
        ...mapOrder(result.rows[0]),
        plan,
      },
    },
  };
}

/**
 * Reads an order. Mock pending orders are lazily expired after their TTL.
 * Premku orders are expired only when the gateway reports them expired.
 * Also returns the key when the order is paid.
 */
export async function getOrder(orderId) {
  const result = await query('SELECT * FROM orders WHERE order_id = $1', [String(orderId)]);
  const row = result.rows[0];
  if (!row) return { status: 404, body: { success: false, code: 'not_found', message: 'Order not found' } };

  if (
    providerOf(row) === 'mock' &&
    row.status === 'pending' &&
    Date.now() > Date.parse(row.created_at) + ORDER_TTL_MS
  ) {
    // Conditional update so a concurrent mock-pay that already flipped this
    // order to paid is never reported as expired.
    const expired = await query(
      `UPDATE orders SET status = 'expired' WHERE order_id = $1 AND status = 'pending' RETURNING order_id`,
      [row.order_id],
    );
    if (expired.rows.length > 0) {
      row.status = 'expired';
    } else {
      const fresh = await query('SELECT * FROM orders WHERE order_id = $1', [row.order_id]);
      if (fresh.rows[0]) Object.assign(row, fresh.rows[0]);
    }
  }

  const plan = await findPlan(row.plan_id);
  let key = null;
  if (row.status === 'paid' && row.key_id) {
    const keyResult = await query('SELECT * FROM keys WHERE id = $1', [row.key_id]);
    const keyRow = keyResult.rows[0];
    if (keyRow) {
      key = {
        key: keyRow.key,
        hwid: keyRow.hwid,
        expires_at: keyRow.expires_at,
        first_used_at: keyRow.first_used_at,
      };
    }
  }

  return {
    status: 200,
    body: { success: true, data: { ...mapOrder(row, { includeQr: true }), plan, key } },
  };
}

/** Generates a unique key and stores the paid order + key link inside `client`'s transaction. */
async function issueOrderKey(client, row) {
  let key;
  let attempts = 0;
  do {
    key = generateKey();
    attempts++;
    const check = await client.query('SELECT 1 AS x FROM keys WHERE "key" = $1', [key]);
    if (check.rows.length === 0) break;
  } while (attempts < 100);

  // Read the plan on the same transaction client: calling the pool-backed
  // findPlan() here would need a second pool connection while this one is
  // held, which can exhaust the pool (max 10) under concurrent checkouts.
  const planResult = await client.query('SELECT * FROM plans WHERE id = $1', [Number(row.plan_id)]);
  const planRow = planResult.rows[0] || null;
  const plan = planRow
    ? {
        code: planRow.code,
        price_idr: planRow.price_idr,
        minutes: planRow.minutes ?? null,
      }
    : null;
  const durationMs = plan?.minutes
    ? Number(plan.minutes) * 60_000
    : row.duration_days * 86_400_000;
  const expiresAt = new Date(Date.now() + durationMs).toISOString();
  const note = `order ${row.order_id}`;
  await client.query(
    `INSERT INTO keys ("key", note, expires_at, source, order_id, plan_code, price_idr)
     VALUES ($1, $2, $3, 'order', $4, $5, $6)`,
    [key, note, expiresAt, row.order_id, plan?.code ?? null, plan?.price_idr ?? row.amount_idr],
  );
  const idResult = await client.query('SELECT id FROM keys WHERE "key" = $1', [key]);
  const keyId = idResult.rows[0].id;

  await client.query(
    `UPDATE orders SET status = 'paid', key_id = $1, paid_at = $2, canceled_at = NULL WHERE id = $3`,
    [keyId, new Date().toISOString(), row.id],
  );
  return keyId;
}

/** Marks a Premku order paid exactly once and issues its key (idempotent). */
async function settlePremkuOrder(orderId) {
  const client = await getClient();
  let early = null;
  try {
    await client.query('BEGIN');

    const selResult = await client.query('SELECT * FROM orders WHERE order_id = $1 FOR UPDATE', [String(orderId)]);
    const row = selResult.rows[0];
    if (!row) {
      await client.query('ROLLBACK');
      early = { status: 404, body: { success: false, code: 'not_found', message: 'Order not found' } };
    } else if (providerOf(row) !== 'premku') {
      await client.query('ROLLBACK');
      early = {
        status: 409,
        body: { success: false, code: 'not_premku_order', message: 'Order is not a Premku order' },
      };
    } else if (row.status === 'paid') {
      // Another poll/request already settled it; the key is already linked.
      await client.query('ROLLBACK');
    } else {
      await issueOrderKey(client, row);
      await client.query('COMMIT');
    }
  } catch (err) {
    try {
      await client.query('ROLLBACK');
    } catch {
      // already rolled back
    }
    throw err;
  } finally {
    // Release before getOrder() so the pool connection is not held while the
    // follow-up read checks out a connection of its own.
    client.release();
  }
  if (early) return early;
  return getOrder(orderId);
}

// Per-order coordination for Premku status checks:
// - state.promise: concurrent polls (multiple tabs, reload bursts) share one call
// - state.lastAt: short in-memory cooldown before the next gateway call
// - orders.premku_synced_at: shared cooldown across serverless instances
const premkuSyncs = new Map();

function prunePremkuSyncs(now) {
  if (premkuSyncs.size < 500) return;
  for (const [id, state] of premkuSyncs) {
    if (!state.promise && now - state.lastAt > 10 * 60_000) premkuSyncs.delete(id);
  }
}

async function refreshPremkuOrder(row) {
  let gatewayStatus;
  try {
    gatewayStatus = await getPremkuDepositStatus(row.premku_invoice);
  } catch (err) {
    return {
      status: 502,
      body: {
        success: false,
        code: 'payment_gateway_error',
        message: err.message || 'Gagal mengecek status pembayaran',
      },
    };
  }

  if (gatewayStatus === 'paid') return settlePremkuOrder(row.order_id);
  if (gatewayStatus === 'expired') {
    await query(`UPDATE orders SET status = 'expired' WHERE order_id = $1 AND status = 'pending'`, [row.order_id]);
  } else if (gatewayStatus === 'canceled') {
    await query(
      `UPDATE orders SET status = 'canceled', canceled_at = $1 WHERE order_id = $2 AND status = 'pending'`,
      [new Date().toISOString(), row.order_id],
    );
  }
  return getOrder(row.order_id);
}

/**
 * Syncs a Premku order with the gateway. For mock orders this is equivalent to
 * getOrder (lazy TTL expiry). Returns { status, body }.
 *
 * Gateway status checks are deduplicated and throttled per order so reloads,
 * multiple tabs, or concurrent polls cannot pile up requests on Premku.
 */
export async function syncOrder(orderId) {
  const id = String(orderId);
  const result = await query('SELECT * FROM orders WHERE order_id = $1', [id]);
  const row = result.rows[0];
  if (!row) return { status: 404, body: { success: false, code: 'not_found', message: 'Order not found' } };
  if (providerOf(row) !== 'premku' || row.status !== 'pending' || !row.premku_invoice) {
    const state = premkuSyncs.get(id);
    if (state && !state.promise) premkuSyncs.delete(id);
    return getOrder(id);
  }

  const now = Date.now();
  prunePremkuSyncs(now);

  // Same server process: join an in-flight check, or answer from local state
  // while the cooldown is active (no gateway call at all).
  const state = premkuSyncs.get(id);
  if (state?.promise) return state.promise;
  if (state && PREMKU_SYNC_MIN_INTERVAL_MS > 0 && now - state.lastAt < PREMKU_SYNC_MIN_INTERVAL_MS) {
    return getOrder(id);
  }

  // Cross-instance cooldown: atomically claim this order's next gateway check.
  const cutoff = new Date(now - PREMKU_SYNC_MIN_INTERVAL_MS).toISOString();
  const claim = await query(
    `UPDATE orders SET premku_synced_at = $2
      WHERE order_id = $1
        AND status = 'pending'
        AND payment_provider = 'premku'
        AND (premku_synced_at IS NULL OR premku_synced_at <= $3)
      RETURNING order_id`,
    [id, new Date(now).toISOString(), cutoff],
  );
  if (claim.rows.length === 0) {
    return getOrder(id);
  }

  const promise = refreshPremkuOrder(row).finally(() => {
    const cur = premkuSyncs.get(id);
    if (cur && cur.promise === promise) cur.promise = null;
  });
  premkuSyncs.set(id, { lastAt: now, promise });
  return promise;
}

/**
 * Mock payment confirmation (stand-in for a payment gateway webhook).
 * Only for mock orders; Premku orders are settled from /api/pay_status.
 * Marks the order paid and issues exactly one key (idempotent).
 */
export async function payOrder(orderId) {
  const client = await getClient();
  try {
    await client.query('BEGIN');

    const selResult = await client.query('SELECT * FROM orders WHERE order_id = $1 FOR UPDATE', [String(orderId)]);
    const row = selResult.rows[0];
    if (!row) {
      await client.query('ROLLBACK');
      return { status: 404, body: { success: false, code: 'not_found', message: 'Order not found' } };
    }
    if (providerOf(row) !== 'mock') {
      await client.query('ROLLBACK');
      return {
        status: 403,
        body: { success: false, code: 'mock_pay_disabled', message: 'Order ini memakai pembayaran Premku' },
      };
    }
    // Idempotency: a repeated call returns the same key.
    if (row.status === 'paid') {
      await client.query('ROLLBACK');
      return getOrder(row.order_id);
    }
    if (row.status !== 'pending') {
      await client.query('ROLLBACK');
      return {
        status: 409,
        body: { success: false, code: 'order_not_pending', message: `Order is ${row.status}` },
      };
    }
    if (Date.now() > Date.parse(row.created_at) + ORDER_TTL_MS) {
      await client.query(`UPDATE orders SET status = 'expired' WHERE order_id = $1`, [row.order_id]);
      await client.query('COMMIT');
      return { status: 409, body: { success: false, code: 'order_expired', message: 'Order expired' } };
    }

    await issueOrderKey(client, row);
    await client.query('COMMIT');
    return getOrder(row.order_id);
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

export async function cancelOrder(orderId) {
  const result = await query('SELECT * FROM orders WHERE order_id = $1', [String(orderId)]);
  const row = result.rows[0];
  if (!row) return { status: 404, body: { success: false, code: 'not_found', message: 'Order not found' } };
  if (row.status !== 'pending') {
    return {
      status: 409,
      body: { success: false, code: 'order_not_pending', message: `Order is ${row.status}` },
    };
  }

  if (providerOf(row) === 'premku' && row.premku_invoice) {
    let cancelResult;
    try {
      cancelResult = await cancelPremkuDeposit(row.premku_invoice);
    } catch (err) {
      return {
        status: 502,
        body: {
          success: false,
          code: 'payment_gateway_error',
          message: err.message || 'Gagal membatalkan deposit',
        },
      };
    }

    if (cancelResult.ok) {
      await query(
        `UPDATE orders SET status = 'canceled', canceled_at = $1 WHERE order_id = $2 AND status = 'pending'`,
        [new Date().toISOString(), row.order_id],
      );
      return getOrder(row.order_id);
    }

    // The gateway refused to cancel (probably already paid or expired):
    // check the real status instead of blindly canceling a paid order.
    let gatewayStatus;
    try {
      gatewayStatus = await getPremkuDepositStatus(row.premku_invoice);
    } catch (err) {
      return {
        status: 502,
        body: {
          success: false,
          code: 'payment_gateway_error',
          message: err.message || 'Gagal mengecek status pembayaran',
        },
      };
    }
    if (gatewayStatus === 'paid') return settlePremkuOrder(row.order_id);
    if (gatewayStatus === 'expired') {
      await query(`UPDATE orders SET status = 'expired' WHERE order_id = $1 AND status = 'pending'`, [row.order_id]);
      return getOrder(row.order_id);
    }
    if (gatewayStatus === 'canceled') {
      await query(
        `UPDATE orders SET status = 'canceled', canceled_at = $1 WHERE order_id = $2 AND status = 'pending'`,
        [new Date().toISOString(), row.order_id],
      );
      return getOrder(row.order_id);
    }
    return {
      status: 502,
      body: {
        success: false,
        code: 'payment_gateway_error',
        message: cancelResult.message || 'Gagal membatalkan deposit',
      },
    };
  }

  await query(
    `UPDATE orders SET status = 'canceled', canceled_at = $1 WHERE order_id = $2 AND status = 'pending'`,
    [new Date().toISOString(), row.order_id],
  );
  return getOrder(row.order_id);
}

/** Admin list. Pending mock orders are expired lazily first. */
export async function listOrders({ status, limit = 100, offset = 0 }) {
  // One atomic statement: expire only mock orders that are still pending, so a
  // concurrent mock-pay cannot be overwritten back to expired.
  const expiryCutoff = new Date(Date.now() - ORDER_TTL_MS).toISOString();
  await query(
    `UPDATE orders SET status = 'expired'
      WHERE status = 'pending'
        AND COALESCE(payment_provider, 'mock') <> 'premku'
        AND created_at < $1`,
    [expiryCutoff],
  );

  const valid = ['pending', 'paid', 'expired', 'canceled'];
  const hasFilter = valid.includes(status);
  const where = hasFilter ? 'WHERE o.status = $3' : '';
  const args = [limit, offset, ...(hasFilter ? [status] : [])];

  const rowsResult = await query(
    `SELECT o.*, p.name AS plan_name, k."key" AS license_key
       FROM orders o
       LEFT JOIN plans p ON p.id = o.plan_id
       LEFT JOIN keys  k ON k.id = o.key_id
       ${where}
      ORDER BY o.id DESC LIMIT $1 OFFSET $2`,
    args,
  );

  const countWhere = hasFilter ? 'WHERE o.status = $1' : '';
  const countArgs = hasFilter ? [status] : [];
  const countResult = await query(`SELECT COUNT(*) AS c FROM orders o ${countWhere}`, countArgs);

  const total = Number(countResult.rows[0].c);

  return {
    status: 200,
    body: {
      success: true,
      total,
      count: rowsResult.rows.length,
      data: rowsResult.rows.map((r) => ({
        ...mapOrder(r),
        plan_name: r.plan_name,
        license_key: r.license_key,
        ip: r.ip,
      })),
    },
  };
}
