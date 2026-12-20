// Temporary admin UI verification: boots dev server on NeonDB, seeds
// sample rows, then drives every admin flow with Playwright.
import { spawn } from 'node:child_process';
import { query } from './src/lib/db.js';
import { chromium } from 'playwright';

const PORT = 3600 + Math.floor(Math.random() * 200);
const TOKEN = 'dev-token-' + Math.random().toString(36).slice(2, 10);
const base = `http://127.0.0.1:${PORT}`;

// ── seed (schema mirrors src/lib/db.js exactly) ─────────────────────────────
const now = Date.now();
const iso = (ms) => new Date(ms).toISOString();

// Clean up any previous test data first.
await query('DELETE FROM keys WHERE "key" LIKE $1', ['NOIR-%']);
await query('DELETE FROM orders');
await query('DELETE FROM trials');

// Seed plans (idempotent).
await query(`
  INSERT INTO plans (code, name, price_idr, duration_days, active, sort)
  VALUES ('1d', '1 Hari', 5000, 1, 1, 1),
         ('7d', '1 Minggu', 25000, 7, 1, 2),
         ('30d', '1 Bulan', 75000, 30, 1, 3)
  ON CONFLICT (code) DO NOTHING
`);

const rows = [
  ['NOIR-AAAA-1111', 'HWID-8F92A1C0D4E', 'QRIS NR-261213-A1', 0, iso(now + 27 * 864e5), 'order', '7d', 25000],
  ['NOIR-BBBB-2222', null, 'Manual Admin', 0, iso(now + 23 * 36e5), null, null, null],
  ['NOIR-CCCC-3333', 'HWID-7C4421B9', 'Free Trial IP', 0, iso(now + 42 * 6e4), 'trial', 'trial', null],
  ['NOIR-DDDD-4444', 'HWID-9E214D0', 'expired one', 0, iso(now - 2 * 36e5), 'order', '1d', 5000],
  ['NOIR-EEEE-5555', 'HWID-5B88C3E', 'chargeback', 1, iso(now + 10 * 864e5), 'order', '30d', 75000],
];
for (const [k, h, n, b, e, s, p, pr] of rows) {
  await query(
    'INSERT INTO keys ("key", hwid, note, banned, expires_at, created_at, source, plan_code, price_idr) VALUES ($1,$2,$3,$4,$5,$6,$7,$8,$9)',
    [k, h, n, b, e, iso(now - 6e5), s, p, pr],
  );
}

// Get plan ids for orders.
const planResult = await query('SELECT id, code FROM plans ORDER BY sort');
const planIds = {};
for (const r of planResult.rows) planIds[r.code] = r.id;

await query(
  `INSERT INTO orders (order_id, plan_id, amount_idr, duration_days, status, created_at, paid_at)
   VALUES ('NR-261213-AAAA1111', $1, 75000, 30, 'paid', $2, $3)`,
  [planIds['30d'], iso(now - 36e5), iso(now - 35e5)],
);
await query(
  `INSERT INTO orders (order_id, plan_id, amount_idr, duration_days, status, created_at, paid_at)
   VALUES ('NR-261213-BBBB2222', $1, 25000, 7, 'pending', $2, NULL)`,
  [planIds['7d'], iso(now - 6e5)],
);
await query(
  `INSERT INTO orders (order_id, plan_id, amount_idr, duration_days, status, created_at, paid_at)
   VALUES ('NR-261213-CCCC3333', $1, 5000, 1, 'expired', $2, NULL)`,
  [planIds['1d'], iso(now - 72e5)],
);

// ── server ────────────────────────────────────────────────────────────────
const server = spawn(process.execPath, ['node_modules/next/dist/bin/next', 'start', '-p', String(PORT)], {
  env: { ...process.env, ADMIN_TOKEN: TOKEN, NODE_ENV: 'production' },
  stdio: ['ignore', 'pipe', 'pipe'],
});
let log = '';
server.stdout.on('data', (d) => (log += d));
server.stderr.on('data', (d) => (log += d));
for (let i = 0; i < 160; i++) {
  try {
    if ((await fetch(base + '/health')).ok) break;
  } catch {}
  await new Promise((r) => setTimeout(r, 250));
}

// ── browser ───────────────────────────────────────────────────────────────
let failed = 0;
function check(name, cond, detail) {
  console.log((cond ? 'ok    ' : 'FAIL  ') + name + (detail !== undefined && !cond ? ' — ' + JSON.stringify(detail) : ''));
  if (!cond) failed++;
}

const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 1360, height: 1000 } });
const errors = [];
page.on('pageerror', (e) => errors.push(e.message));
page.on('console', (m) => {
  if (m.type() === 'error' && !/status of (401|404|409|400)/.test(m.text())) errors.push('console: ' + m.text());
});
page.on('dialog', (d) => d.accept());

const shot = (name) => page.screenshot({ path: name + '.png', fullPage: true });

try {
  await page.goto(base + '/admin', { waitUntil: 'networkidle' });
  check('brand + locked badge', (await page.locator('.admin-title').innerText()).includes('license admin'));
  check('conn badge locked', (await page.locator('.conn-badge').innerText()).trim().toLowerCase().includes('locked'));
  check('workspace hidden before login', (await page.locator('.admin-workspace').count()) === 0);
  await shot('01-locked');

  // Sample-token helper is dev-only; in production it must not leak the token.
  const demoTok = await page.request.get(base + '/api/v1/admin/demo-token');
  check('demo-token 404 in production', demoTok.status() === 404, demoTok.status());

  await page.locator('#token').fill(TOKEN);
  await page.getByRole('button', { name: 'Connect' }).click();
  await page.locator('.admin-workspace').waitFor({ timeout: 10000 });
  check('kpis visible', (await page.locator('.kpi-card').count()) === 4);
  const kpiText = (await page.locator('.kpi-grid').innerText()).replace(/\n/g, ' | ');
  check('kpi shows real numbers', /5/.test(kpiText), kpiText);
  check('keys table rows', (await page.locator('.admin-table tbody tr').count()) === 5);
  check('status pills: active/trial/expired/revoked', (await page.locator('.status-pill.tone-emerald').count()) >= 1 && (await page.locator('.status-pill.tone-violet').count()) >= 1 && (await page.locator('.status-pill.tone-zinc').count()) >= 1 && (await page.locator('.status-pill.tone-rose').count()) >= 1);
  check('hwid masked', (await page.locator('.hwid-chip[title="HWID-8F92A1C0D4E"]').innerText()).includes('…'));
  await shot('02-dashboard');

  // filter pills
  await page.locator('.filter-pill', { hasText: 'Trial' }).click();
  check('Trial filter -> 1 row', (await page.locator('.admin-table tbody tr').count()) === 1);
  await page.locator('.filter-pill', { hasText: 'Revoked' }).click();
  check('Revoked filter -> 1 row', (await page.locator('.admin-table tbody tr').count()) === 1);
  await page.locator('.filter-pill', { hasText: 'All' }).click();
  check('All filter -> 5 rows', (await page.locator('.admin-table tbody tr').count()) === 5);

  // search
  await page.locator('.search-input').fill('BBBB');
  await page.waitForTimeout(700);
  check('search narrows to 1', (await page.locator('.admin-table tbody tr').count()) === 1);
  await page.locator('.search-input').fill('');
  await page.waitForTimeout(700);
  check('search cleared -> 5', (await page.locator('.admin-table tbody tr').count()) === 5);

  // Extend +1d on the unbound key (23h left)
  const extendRow = page.locator('.admin-table tbody tr', { hasText: 'NOIR-BBBB-2222' });
  await extendRow.locator('.chip-btn.violet').click();
  await page.waitForTimeout(600);
  const toasts = await page.locator('.toast').allInnerTexts();
  check('extend toast', toasts.some((t) => t.includes('+1 hari')), toasts);

  // Revoke / restore on the QRIS key
  const revokeRow = page.locator('.admin-table tbody tr', { hasText: 'NOIR-AAAA-1111' });
  await revokeRow.locator('.chip-btn.amber').click();
  await page.waitForTimeout(600);
  check('revoke toast', (await page.locator('.toast.show').innerText()).includes('dibekukan'));

  // reset HWID disabled for unbound
  const unboundRow = page.locator('.admin-table tbody tr', { hasText: 'NOIR-BBBB-2222' });
  check('reset disabled when unbound', await unboundRow.locator('.chip-btn', { hasText: 'Reset HWID' }).isDisabled());

  // edit dialog for the bound key
  const boundRow = page.locator('.admin-table tbody tr', { hasText: 'NOIR-AAAA-1111' });
  await boundRow.locator('.chip-btn', { hasText: 'Edit' }).click();
  await page.locator('.edit-dialog').waitFor();
  await shot('03-edit');
  await page.locator('.edit-dialog #edit-note').fill('edited by ui test');
  await page.getByRole('button', { name: 'Simpan perubahan' }).click();
  await page.waitForTimeout(800);
  check('edit saves note', (await page.locator('.admin-table tbody').innerText()).includes('edited by ui test'));
  check('edit dialog closed', (await page.locator('.edit-dialog').count()) === 0);

  // delete the revoked key (EEEE is seeded banned)
  const delRow = page.locator('.admin-table tbody tr', { hasText: 'NOIR-EEEE-5555' });
  await delRow.locator('.copy-icon.danger').click();
  await page.waitForTimeout(800);
  check('delete removes row', (await page.locator('.admin-table tbody tr').count()) === 4);

  // generate dialog
  await page.getByRole('button', { name: 'Generate Keys' }).click();
  await page.locator('.gen-dialog').waitFor();
  await page.locator('.plan-choice', { hasText: '1 Hari' }).click();
  await page.locator('#gen-qty').fill('2');
  await page.locator('#gen-note').fill('ui test batch');
  await page.getByRole('button', { name: 'Generate Sekarang' }).click();
  await page.locator('.gen-dialog .keys-out pre').waitFor({ timeout: 8000 });
  const generated = (await page.locator('.gen-dialog .keys-out pre').innerText()).trim().split('\n');
  check('generate returns 2 keys', generated.length === 2 && /^NOIR-[A-Z0-9]{4}-[A-Z0-9]{4}$/.test(generated[0]), generated);
  await shot('04-generate-result');
  await page.getByRole('button', { name: 'Selesai' }).click();
  await page.waitForTimeout(600);
  check('generated keys in table', (await page.locator('.admin-table tbody').innerText()).includes(generated[0]));

  // orders tab
  await page.locator('.segmented-btn', { hasText: 'Orders' }).click();
  await page.locator('.orders-panel').waitFor();
  check('orders rows', (await page.locator('.orders-panel tbody tr').count()) === 3);
  check('pending badge + cancel enabled', (await page.locator('.orders-panel .btn-ghost.danger-text').count()) === 1);
  await shot('05-orders');
  await page.locator('.orders-panel .btn-ghost.danger-text').click();
  await page.waitForTimeout(700);
  check('order canceled', /CANCELED|Dibatalkan/i.test(await page.locator('.orders-panel tbody').innerText()));

  // prices tab
  await page.locator('.segmented-btn', { hasText: 'Prices' }).click();
  await page.locator('.price-cards-grid').waitFor();
  check('3 plan cards', (await page.locator('.plan-edit').count()) === 3);
  check('save disabled before edits', await page.getByRole('button', { name: 'Save Changes' }).isDisabled());
  await page.locator('#price-2').fill('30000');
  await page.waitForTimeout(200);
  check('save enabled after edit', await page.getByRole('button', { name: 'Save Changes' }).isEnabled());
  await page.getByRole('button', { name: 'Save Changes' }).click();
  await page.waitForTimeout(800);
  check('save confirms', (await page.locator('.inline-status.ok').first().innerText()).includes('tersimpan'));
  // trial config
  await page.locator('#trial-hours').fill('2');
  await page.getByRole('button', { name: 'Simpan trial' }).click();
  await page.waitForTimeout(700);
  check('trial saved', (await page.locator('.inline-status.ok').last().innerText()).includes('2 jam'));
  await shot('06-prices');

  // storefront reflects the new price
  const landing = await page.request.get(base + '/');
  check('landing shows new price', (await landing.text()).includes('Rp 30.000'));

  // settings tab
  await page.locator('.segmented-btn', { hasText: 'Settings' }).click();
  await page.locator('.settings-grid').waitFor();
  await page.locator('#s-name').fill('noir beta');
  await page.getByRole('button', { name: 'Simpan', exact: true }).click();
  await page.waitForTimeout(700);
  check('settings saved', (await page.locator('.settings-grid .inline-status.ok').innerText()).includes('Tersimpan'));

  // refresh keeps session
  await page.reload({ waitUntil: 'networkidle' });
  check('auto-reconnect after reload', (await page.locator('.admin-workspace').count()) === 1);

  // clear
  await page.getByRole('button', { name: 'Clear' }).click();
  check('clear locks workspace', (await page.locator('.admin-workspace').count()) === 0);

  // mobile overflow
  await page.setViewportSize({ width: 390, height: 844 });
  await page.locator('#token').fill(TOKEN);
  await page.getByRole('button', { name: 'Connect' }).click();
  await page.locator('.admin-workspace').waitFor();
  const overflow = await page.evaluate(() => document.documentElement.scrollWidth - document.documentElement.clientWidth);
  check('no horizontal overflow on mobile', overflow <= 1, overflow);
  await shot('07-mobile');
  await page.setViewportSize({ width: 1360, height: 1000 });

  check('no page errors', errors.length === 0, errors);
} catch (err) {
  failed++;
  console.error('CRASH', err.message);
} finally {
  await browser.close();
  server.kill();
  // Clean up test data + restore settings the UI test changed.
  await query('DELETE FROM keys WHERE "key" LIKE $1', ['NOIR-%']);
  await query('DELETE FROM orders');
  await query('DELETE FROM trials');
  await query(`INSERT INTO settings (name, value) VALUES ('trial_hours', '1')
               ON CONFLICT (name) DO UPDATE SET value = EXCLUDED.value`);
  await query(`INSERT INTO settings (name, value) VALUES ('store_name', 'noir')
               ON CONFLICT (name) DO UPDATE SET value = EXCLUDED.value`);
  await query(`UPDATE plans SET price_idr = CASE code
                 WHEN '1d' THEN 5000 WHEN '7d' THEN 25000 WHEN '30d' THEN 75000
                 ELSE price_idr END`);
  const { pool } = await import('./src/lib/db.js');
  await pool.end();
  if (failed) console.log('\n--- server log tail ---\n' + log.slice(-3000));
  console.log(failed ? `${failed} FAILED` : 'ALL CHECKS PASSED');
  process.exitCode = failed ? 1 : 0;
}
