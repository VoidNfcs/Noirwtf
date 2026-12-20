import { query } from './db.js';

/**
 * Admin dashboard aggregates. Everything is computed server-side so the KPI
 * cards reflect the whole database rather than the currently loaded table page.
 */
export async function adminStats({ recent = 5 } = {}) {
  const nowIso = new Date().toISOString();

  const keysResult = await query(
    `SELECT
       COUNT(*)::int AS total,
       COUNT(*) FILTER (
         WHERE banned = 0 AND (expires_at IS NULL OR expires_at > $1)
       )::int AS active,
       COUNT(*) FILTER (
         WHERE first_used_at IS NULL AND banned = 0
       )::int AS unused,
       COUNT(*) FILTER (
         WHERE banned = 0 AND hwid IS NOT NULL AND (expires_at IS NULL OR expires_at > $1)
       )::int AS bound,
       COUNT(*) FILTER (
         WHERE banned = 0 AND (expires_at IS NULL OR expires_at > $1)
           AND (source = 'trial' OR plan_code = 'trial')
       )::int AS trial_active,
       COUNT(*) FILTER (WHERE banned = 1)::int AS revoked
     FROM keys`,
    [nowIso],
  );
  const keys = keysResult.rows[0];

  const paidResult = await query(`
    SELECT COALESCE(SUM(amount_idr), 0) AS revenue, COUNT(*) AS count
      FROM orders
     WHERE status = 'paid'
       AND SUBSTRING(paid_at FROM 1 FOR 10) = TO_CHAR(NOW() AT TIME ZONE 'UTC', 'YYYY-MM-DD')
  `);
  const paid = paidResult.rows[0];

  const trialsResult = await query(`
    SELECT COUNT(*) AS count FROM trials
     WHERE SUBSTRING(created_at FROM 1 FOR 10) = TO_CHAR(NOW() AT TIME ZONE 'UTC', 'YYYY-MM-DD')
  `);

  const ordersTodayResult = await query(`
    SELECT COUNT(*) AS count FROM orders
     WHERE SUBSTRING(created_at FROM 1 FOR 10) = TO_CHAR(NOW() AT TIME ZONE 'UTC', 'YYYY-MM-DD')
  `);

  const ordersTotalsResult = await query(`
    SELECT
      COUNT(*)::int AS total,
      COUNT(*) FILTER (WHERE status = 'pending')::int AS pending,
      COUNT(*) FILTER (WHERE status = 'paid')::int AS paid,
      COALESCE(SUM(amount_idr) FILTER (WHERE status = 'paid'), 0) AS revenue
    FROM orders
  `);
  const ordersTotals = ordersTotalsResult.rows[0];

  const limit = Math.min(Math.max(Number(recent) || 5, 1), 20);
  const recentResult = await query('SELECT * FROM keys ORDER BY id DESC LIMIT $1', [limit]);

  return {
    status: 200,
    body: {
      success: true,
      data: {
        keys: {
          total: Number(keys.total || 0),
          active: Number(keys.active || 0),
          unused: Number(keys.unused || 0),
          bound: Number(keys.bound || 0),
          trial_active: Number(keys.trial_active || 0),
          revoked: Number(keys.revoked || 0),
        },
        orders_today: {
          count: Number(ordersTodayResult.rows[0].count || 0),
          paid: Number(paid.count || 0),
          revenue_idr: Number(paid.revenue || 0),
        },
        orders: {
          total: Number(ordersTotals.total || 0),
          pending: Number(ordersTotals.pending || 0),
          paid: Number(ordersTotals.paid || 0),
          revenue_idr: Number(ordersTotals.revenue || 0),
        },
        trials_today: Number(trialsResult.rows[0].count || 0),
        recent: recentResult.rows.map((k) => ({
          key: k.key,
          plan_code: k.plan_code || null,
          source: k.source || null,
          banned: !!k.banned,
          used: !!k.first_used_at,
          expires_at: k.expires_at,
        })),
      },
    },
  };
}
