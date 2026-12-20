import { query } from './db.js';

export async function adminStats({ recent = 5 } = {}) {
  const keysResult = await query(`
    SELECT
      COUNT(*) AS total,
      SUM(CASE WHEN banned = 0 AND (expires_at IS NULL OR expires_at > (TO_CHAR(NOW() AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS.MS"Z"'))) THEN 1 ELSE 0 END) AS active,
      SUM(CASE WHEN first_used_at IS NULL AND banned = 0 THEN 1 ELSE 0 END) AS unused
    FROM keys
  `);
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

  const ordersResult = await query(`
    SELECT COUNT(*) AS count FROM orders
     WHERE SUBSTRING(created_at FROM 1 FOR 10) = TO_CHAR(NOW() AT TIME ZONE 'UTC', 'YYYY-MM-DD')
  `);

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
        },
        orders_today: {
          count: Number(ordersResult.rows[0].count || 0),
          paid: Number(paid.count || 0),
          revenue_idr: Number(paid.revenue || 0),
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
