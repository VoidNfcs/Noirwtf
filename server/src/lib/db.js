import { Pool } from 'pg';

const pool = new Pool({
  connectionString: process.env.DATABASE_URL,
  max: 10,
  idleTimeoutMillis: 30_000,
  connectionTimeoutMillis: 10_000,
});

pool.on('error', (err) => {
  console.error('[pg] unexpected error on idle client', err);
});

// ── Schema setup (runs once on first import) ────────────────────────────────
async function initSchema() {
  await pool.query(`
    CREATE TABLE IF NOT EXISTS keys (
      id            SERIAL PRIMARY KEY,
      "key"         TEXT    NOT NULL UNIQUE,
      hwid          TEXT,
      note          TEXT,
      banned        INTEGER NOT NULL DEFAULT 0,
      expires_at    TEXT,
      first_used_at TEXT,
      last_seen_at  TEXT,
      created_at    TEXT    NOT NULL DEFAULT (TO_CHAR(NOW() AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS.MS"Z"')),
      source        TEXT,
      order_id      TEXT,
      trial_ip      TEXT,
      plan_code     TEXT,
      price_idr     INTEGER
    );
  `);

  await pool.query(`
    CREATE TABLE IF NOT EXISTS plans (
      id            SERIAL PRIMARY KEY,
      code          TEXT    NOT NULL UNIQUE,
      name          TEXT    NOT NULL,
      price_idr     INTEGER NOT NULL,
      duration_days REAL    NOT NULL,
      active        INTEGER NOT NULL DEFAULT 1,
      sort          INTEGER NOT NULL DEFAULT 0,
      minutes       INTEGER
    );
  `);

  await pool.query(`
    CREATE TABLE IF NOT EXISTS orders (
      id            SERIAL PRIMARY KEY,
      order_id      TEXT    NOT NULL UNIQUE,
      plan_id       INTEGER NOT NULL,
      amount_idr    INTEGER NOT NULL,
      duration_days REAL    NOT NULL,
      status        TEXT    NOT NULL DEFAULT 'pending',
      qris_payload  TEXT,
      qr_image      TEXT,
      payment_provider TEXT NOT NULL DEFAULT 'mock',
      payment_total INTEGER,
      premku_invoice TEXT,
      premku_synced_at TEXT,
      key_id        INTEGER,
      ip            TEXT,
      created_at    TEXT    NOT NULL DEFAULT (TO_CHAR(NOW() AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS.MS"Z"')),
      paid_at       TEXT,
      canceled_at   TEXT
    );
  `);

  // Add the Premku payment columns to databases created before this gateway.
  await pool.query(`
    ALTER TABLE orders ADD COLUMN IF NOT EXISTS qr_image TEXT;
    ALTER TABLE orders ADD COLUMN IF NOT EXISTS payment_provider TEXT NOT NULL DEFAULT 'mock';
    ALTER TABLE orders ADD COLUMN IF NOT EXISTS payment_total INTEGER;
    ALTER TABLE orders ADD COLUMN IF NOT EXISTS premku_invoice TEXT;
    ALTER TABLE orders ADD COLUMN IF NOT EXISTS premku_synced_at TEXT;
  `);

  await pool.query(`
    CREATE TABLE IF NOT EXISTS trials (
      id            SERIAL PRIMARY KEY,
      ip            TEXT    NOT NULL UNIQUE,
      key_id        INTEGER NOT NULL,
      created_at    TEXT    NOT NULL DEFAULT (TO_CHAR(NOW() AT TIME ZONE 'UTC', 'YYYY-MM-DD"T"HH24:MI:SS.MS"Z"'))
    );
  `);

  await pool.query(`
    CREATE TABLE IF NOT EXISTS settings (
      name          TEXT    PRIMARY KEY,
      value         TEXT    NOT NULL
    );
  `);

  await pool.query('CREATE INDEX IF NOT EXISTS idx_keys_hwid ON keys(hwid);');
  await pool.query('CREATE INDEX IF NOT EXISTS idx_orders_status ON orders(status);');
  await pool.query('CREATE INDEX IF NOT EXISTS idx_orders_key ON orders(key_id);');
  await pool.query(
    'CREATE UNIQUE INDEX IF NOT EXISTS idx_orders_premku_invoice ON orders(premku_invoice) WHERE premku_invoice IS NOT NULL;',
  );

  // Seed default plans (idempotent).
  await pool.query(`
    INSERT INTO plans (code, name, price_idr, duration_days, active, sort)
    VALUES ('1d', '1 Hari', 5000, 1, 1, 1),
           ('7d', '1 Minggu', 25000, 7, 1, 2),
           ('30d', '1 Bulan', 75000, 30, 1, 3)
    ON CONFLICT (code) DO NOTHING;
  `);
}

// Initialize schema lazily on first query.
let schemaReady = null;
function ensureSchema() {
  if (!schemaReady) schemaReady = initSchema();
  return schemaReady;
}

/** Wraps a query so schema is always initialized first. */
export async function query(text, params) {
  await ensureSchema();
  return pool.query(text, params);
}

/** Gets a dedicated client (for transactions). Caller must release(). */
export async function getClient() {
  await ensureSchema();
  return pool.connect();
}

export { pool };
export default pool;
