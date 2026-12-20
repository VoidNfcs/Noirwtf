// Temporary admin UI verification: boots a production Next.js server against
// the configured DB, seeds sample rows, then drives every admin flow (incl.
// confirm dialogs, trial toggle and responsive layouts) with Playwright.
import { spawn } from 'node:child_process';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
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
await query(`UPDATE plans SET price_idr = CASE code
               WHEN '1d' THEN 5000 WHEN '7d' THEN 25000 WHEN '30d' THEN 75000
               ELSE price_idr END`);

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

async function waitFor(fn, timeout = 6000, interval = 120) {
  const deadline = Date.now() + timeout;
  while (Date.now() < deadline) {
    try {
      if (await fn()) return true;
    } catch {}
    await new Promise((r) => setTimeout(r, interval));
  }
  return false;
}

const FORBIDDEN_COPY = [
  'Paste Sample Token',
  'Admin endpoints are protected',
  'server/.env',
  '/.env',
  'ADMIN_TOKEN',
];
function leakedCopy(html) {
  return FORBIDDEN_COPY.filter((s) => html.includes(s));
}

const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 1360, height: 1000 } });
const errors = [];
page.on('pageerror', (e) => errors.push(e.message));
page.on('console', (m) => {
  if (m.type() === 'error' && !/status of (401|404|409|400|403)/.test(m.text())) errors.push('console: ' + m.text());
});

const shot = (name) => page.screenshot({ path: join(tmpdir(), `noir-admin-${name}.png`), fullPage: true });

async function openTab(label) {
  await page.locator('.segmented-btn', { hasText: label }).click();
}

async function measureLayout() {
  return page.evaluate(() => {
    const doc = document.documentElement;
    const root = document.querySelector('.admin-root');
    const cols = (sel) => {
      const el = document.querySelector(sel);
      if (!el) return 0;
      const tpl = getComputedStyle(el).gridTemplateColumns;
      if (!tpl || tpl === 'none') return 0;
      return tpl.trim().split(/\s+/).filter(Boolean).length;
    };
    const tr = document.querySelector('.responsive-table tbody tr:not(.table-state-row)');
    const thead = document.querySelector('.responsive-table thead');
    const tableScroll = document.querySelector('.table-scroll');
    const input = document.querySelector('.admin-input');
    const modal = document.querySelector('.modal-panel');
    const backdrop = modal?.closest('.modal-backdrop');
    let modalInfo = null;
    if (modal && backdrop) {
      const rect = modal.getBoundingClientRect();
      const cs = getComputedStyle(modal);
      modalInfo = {
        align: getComputedStyle(backdrop).alignItems,
        topRadius: cs.borderTopLeftRadius,
        bottomRadius: cs.borderBottomLeftRadius,
        left: rect.left,
        right: rect.right,
        bottom: rect.bottom,
        width: rect.width,
        vh: window.innerHeight,
        vw: window.innerWidth,
        bodyOverflow: document.body.style.overflow,
      };
    }
    return {
      docOverflow: doc.scrollWidth - doc.clientWidth,
      rootOverflow: root ? root.scrollWidth - root.clientWidth : 0,
      kpiCols: cols('.kpi-grid'),
      priceCols: cols('.price-cards-grid'),
      priceCards: document.querySelectorAll('.plan-edit').length,
      rowDisplay: tr ? getComputedStyle(tr).display : '',
      theadPos: thead ? getComputedStyle(thead).position : '',
      tableScrollOverflow: tableScroll ? tableScroll.scrollWidth - tableScroll.clientWidth : 0,
      inputFont: input ? getComputedStyle(input).fontSize : '',
      modal: modalInfo,
    };
  });
}

try {
  await page.goto(base + '/admin', { waitUntil: 'networkidle' });
  check('brand + locked badge', (await page.locator('.admin-title').innerText()).includes('license admin'));
  check('conn badge locked', (await page.locator('.conn-badge').innerText()).trim().toLowerCase().includes('locked'));
  check('workspace hidden before login', (await page.locator('.admin-workspace').count()) === 0);
  await shot('01-locked');

  // Production must not ship dev helpers, secret hints or placeholder paths.
  const lockedHtml = await page.content();
  check('locked admin has no forbidden copy/secret hints', leakedCopy(lockedHtml).length === 0, leakedCopy(lockedHtml));
  check('token input placeholder is neutral', (await page.locator('#token').getAttribute('placeholder')) === 'Masukkan token admin');

  const adminRes = await page.request.get(base + '/admin');
  const h = adminRes.headers();
  check(
    'admin page security headers',
    (h['cache-control'] || '').includes('no-store') &&
      (h['x-robots-tag'] || '').includes('noindex') &&
      h['x-frame-options'] === 'DENY' &&
      h['x-content-type-options'] === 'nosniff' &&
      h['referrer-policy'] === 'no-referrer',
    { cc: h['cache-control'], robots: h['x-robots-tag'], frame: h['x-frame-options'] },
  );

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
  const dashboardHtml = await page.content();
  check('connected admin has no forbidden copy/secret hints', leakedCopy(dashboardHtml).length === 0, leakedCopy(dashboardHtml));
  await shot('02-dashboard');

  // filter pills
  await page.locator('.filter-pill', { hasText: 'Trial' }).click();
  const trialFiltered = await waitFor(async () => (await page.locator('.admin-table tbody tr').count()) === 1);
  check('Trial filter -> 1 row', trialFiltered, await page.locator('.admin-table tbody tr').allInnerTexts());
  await page.locator('.filter-pill', { hasText: 'Revoked' }).click();
  const revokedFiltered = await waitFor(async () => (await page.locator('.admin-table tbody tr').count()) === 1);
  check('Revoked filter -> 1 row', revokedFiltered, await page.locator('.admin-table tbody tr').allInnerTexts());
  await page.locator('.filter-pill', { hasText: 'All' }).click();
  const allFiltered = await waitFor(async () => (await page.locator('.admin-table tbody tr').count()) === 5);
  check('All filter -> 5 rows', allFiltered, await page.locator('.admin-table tbody tr').allInnerTexts());

  // search (debounced 250ms)
  await page.locator('.search-input').fill('BBBB');
  const searchNarrowed = await waitFor(async () => (await page.locator('.admin-table tbody tr').count()) === 1);
  check('search narrows to 1', searchNarrowed, await page.locator('.admin-table tbody tr').allInnerTexts());
  await page.locator('.search-input').fill('');
  const searchCleared = await waitFor(async () => (await page.locator('.admin-table tbody tr').count()) === 5);
  check('search cleared -> 5', searchCleared, {
    count: await page.locator('.admin-table tbody tr').count(),
    q: await page.locator('.search-input').inputValue(),
    text: await page.locator('.admin-table tbody').allInnerTexts().catch(() => []),
  });

  // Extend +1d on the unbound key (23h left)
  const extendRow = page.locator('.admin-table tbody tr', { hasText: 'NOIR-BBBB-2222' });
  await extendRow.locator('.chip-btn.violet').click();
  check(
    'extend toast',
    await waitFor(async () => (await page.locator('.toast').allInnerTexts()).some((t) => t.includes('+1 hari'))),
    await page.locator('.toast').allInnerTexts(),
  );

  // Revoke uses an accessible confirm dialog; Escape cancels safely first.
  const revokeRow = page.locator('.admin-table tbody tr', { hasText: 'NOIR-AAAA-1111' });
  await revokeRow.locator('.chip-btn.amber').click();
  await page.locator('.confirm-dialog').waitFor();
  check('revoke confirm dialog title', (await page.locator('.confirm-dialog').innerText()).includes('Bekukan key ini?'));
  await page.keyboard.press('Escape');
  await page.locator('.confirm-dialog').waitFor({ state: 'detached' });
  check('escape cancels confirm without revoking', (await revokeRow.locator('.chip-btn.amber').count()) === 1);

  await revokeRow.locator('.chip-btn.amber').click();
  await page.locator('.confirm-dialog').waitFor();
  await page.getByRole('button', { name: 'Revoke key' }).click();
  check(
    'revoke toast',
    await waitFor(async () => {
      const t = await page.locator('.toast.show').allInnerTexts();
      return t.some((x) => x.includes('dibekukan'));
    }),
  );
  check(
    'confirm dialog closes after revoke',
    await waitFor(async () => (await page.locator('.confirm-dialog').count()) === 0),
  );
  check('revoked key shows Restore', (await revokeRow.innerText()).includes('Restore'));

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
  check(
    'edit saves note',
    await waitFor(async () => (await page.locator('.admin-table tbody').innerText()).includes('edited by ui test')),
  );
  check(
    'edit dialog closed',
    await waitFor(async () => (await page.locator('.edit-dialog').count()) === 0),
  );

  // delete the revoked key (EEEE is seeded banned) via confirm dialog
  const delRow = page.locator('.admin-table tbody tr', { hasText: 'NOIR-EEEE-5555' });
  await delRow.locator('.copy-icon.danger').click();
  await page.locator('.confirm-dialog').waitFor();
  check('delete confirm names the key', (await page.locator('.confirm-dialog').innerText()).includes('NOIR-EEEE-5555'));
  await page.getByRole('button', { name: 'Hapus permanen' }).click();
  check(
    'delete removes row',
    await waitFor(async () => (await page.locator('.admin-table tbody tr').count()) === 4),
    await page.locator('.admin-table tbody tr').count(),
  );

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
  await page.locator('.gen-dialog').waitFor({ state: 'detached' });
  check(
    'generated keys in table',
    await waitFor(async () => (await page.locator('.admin-table tbody').innerText()).includes(generated[0])),
  );

  // orders tab
  await openTab('Orders');
  await page.locator('.orders-panel').waitFor();
  check('orders rows', (await page.locator('.orders-panel tbody tr').count()) === 3);
  check('pending badge + cancel enabled', (await page.locator('.orders-panel .btn-ghost.danger-text').count()) === 1);
  await shot('05-orders');
  await page.locator('.orders-panel .btn-ghost.danger-text').click();
  await page.locator('.confirm-dialog').waitFor();
  check('cancel order confirm names the order', (await page.locator('.confirm-dialog').innerText()).includes('NR-261213-BBBB2222'));
  await page.getByRole('button', { name: 'Batalkan order' }).click();
  check(
    'order canceled',
    await waitFor(async () => /CANCELED|Dibatalkan/i.test(await page.locator('.orders-panel tbody').innerText())),
  );

  // prices tab
  await openTab('Prices');
  await page.locator('.price-cards-grid').waitFor({ timeout: 8000 });
  check('3 plan cards', (await page.locator('.plan-edit').count()) === 3);
  check('save disabled before edits', await page.getByRole('button', { name: 'Save Changes' }).isDisabled());
  const weekCard = page.locator('.plan-edit', { hasText: 'code: 7d' });
  await weekCard.locator('input.price-input').fill('30000');
  await waitFor(async () => page.getByRole('button', { name: 'Save Changes' }).isEnabled());
  check('save enabled after edit', await page.getByRole('button', { name: 'Save Changes' }).isEnabled());
  await page.getByRole('button', { name: 'Save Changes' }).click();
  check(
    'save confirms',
    await waitFor(async () => {
      const texts = await page.locator('.inline-status.ok').allInnerTexts();
      return texts.some((t) => t.includes('tersimpan'));
    }),
  );

  // trial config: 2 hours, then disable (0) and verify API + landing
  await page.locator('#trial-hours').fill('2');
  await page.getByRole('button', { name: 'Simpan trial' }).click();
  check(
    'trial saved (2 jam)',
    await waitFor(async () => {
      const texts = await page.locator('.inline-status.ok').allInnerTexts();
      return texts.some((t) => t.includes('2 jam'));
    }),
  );
  await shot('06-prices');

  // storefront reflects the new price
  const landing = await (await page.request.get(base + '/')).text();
  check('landing shows new price', landing.includes('Rp 30.000'));

  await page.locator('#trial-hours').fill('0');
  await page.getByRole('button', { name: 'Simpan trial' }).click();
  check(
    'trial disable status',
    await waitFor(async () => {
      const texts = await page.locator('.inline-status.ok').allInnerTexts();
      return texts.some((t) => t.toLowerCase().includes('dinonaktifkan'));
    }),
  );
  check('trial toggle label shows Nonaktif', (await page.locator('.trial-config .toggle-label').innerText()).trim() === 'Nonaktif');
  const trialOff = await page.request.post(base + '/api/trial', {
    headers: { 'content-type': 'application/json' },
    data: '{}',
  });
  const trialOffBody = await trialOff.json();
  check('trial API disabled -> 403 trial_disabled', trialOff.status() === 403 && trialOffBody.code === 'trial_disabled', { status: trialOff.status(), body: trialOffBody });
  const landingOff = await (await page.request.get(base + '/')).text();
  const trialMarkers = ['Coba gratis', 'Ambil trial', 'Free trial', 'trial gratis', 'Apakah ada trial gratis'];
  const leaked = trialMarkers.filter((s) => landingOff.includes(s));
  check('landing hides trial promos while disabled', leaked.length === 0, leaked);
  check('landing still shows pricing while disabled', landingOff.includes('Price list'));

  // restore a positive trial duration
  await page.locator('#trial-hours').fill('1');
  await page.getByRole('button', { name: 'Simpan trial' }).click();
  check(
    'trial restored (1 jam)',
    await waitFor(async () => {
      const texts = await page.locator('.inline-status.ok').allInnerTexts();
      return texts.some((t) => t.includes('1 jam'));
    }),
  );
  const landingOn = await (await page.request.get(base + '/')).text();
  check('landing shows trial promo when enabled', landingOn.includes('Coba ambil') || landingOn.includes('Ambil trial'));

  // settings tab
  await openTab('Settings');
  await page.locator('.settings-grid').waitFor({ timeout: 8000 });
  await page.locator('#s-name').fill('noir beta');
  await page.getByRole('button', { name: 'Simpan', exact: true }).click();
  check(
    'settings saved',
    await waitFor(async () => (await page.locator('.settings-grid .inline-status.ok').innerText()).includes('Tersimpan')),
  );

  // refresh keeps session (desktop)
  await page.setViewportSize({ width: 1360, height: 1000 });
  await page.reload({ waitUntil: 'networkidle' });
  await page.locator('.admin-workspace').waitFor({ timeout: 10000 });
  check('auto-reconnect after reload', (await page.locator('.admin-workspace').count()) === 1);

  // ── responsive checks across phone / tablet / desktop ────────────────────
  const viewports = [
    { width: 360, height: 780, kpi: 1, prices: 1, table: 'cards' },
    { width: 390, height: 844, kpi: 1, prices: 1, table: 'cards' },
    { width: 768, height: 1024, kpi: 2, prices: 2, table: 'table' },
    { width: 1024, height: 768, kpi: 4, prices: 3, table: 'table' },
    { width: 1360, height: 1000, kpi: 4, prices: 3, table: 'table' },
  ];
  for (const vp of viewports) {
    const tag = `${vp.width}px`;
    await page.setViewportSize({ width: vp.width, height: vp.height });
    await page.waitForTimeout(180);

    await openTab('Keys');
    await page.locator('.keys-panel').waitFor();
    const keysM = await measureLayout();
    check(`[${tag}] no document overflow (keys)`, keysM.docOverflow <= 1, keysM.docOverflow);
    check(`[${tag}] no admin-root overflow (keys)`, keysM.rootOverflow <= 1, keysM.rootOverflow);
    check(`[${tag}] kpi columns = ${vp.kpi}`, keysM.kpiCols === vp.kpi, keysM.kpiCols);
    if (vp.table === 'cards') {
      check(`[${tag}] table rows become cards`, keysM.rowDisplay === 'block' && keysM.theadPos === 'absolute', {
        row: keysM.rowDisplay,
        thead: keysM.theadPos,
      });
      check(`[${tag}] stacked table fits viewport`, keysM.tableScrollOverflow <= 1, keysM.tableScrollOverflow);
      if (vp.width <= 639) {
        check(`[${tag}] inputs use 16px font`, keysM.inputFont === '16px', keysM.inputFont);
      }
    } else {
      check(`[${tag}] table keeps table layout`, keysM.rowDisplay === 'table-row', keysM.rowDisplay);
    }
    if (vp.width === 390) await shot('07-mobile-390');
    if (vp.width === 768) await shot('08-tablet-768');

    await openTab('Prices');
    await page.locator('.price-cards-grid').waitFor();
    const pricesM = await measureLayout();
    check(`[${tag}] price grid columns = ${vp.prices}`, pricesM.priceCols === vp.prices && pricesM.priceCards === 3, {
      cols: pricesM.priceCols,
      cards: pricesM.priceCards,
    });
    check(`[${tag}] no document overflow (prices)`, pricesM.docOverflow <= 1, pricesM.docOverflow);
    check(`[${tag}] no admin-root overflow (prices)`, pricesM.rootOverflow <= 1, pricesM.rootOverflow);

    await openTab('Orders');
    await page.locator('.orders-panel').waitFor();
    const ordersM = await measureLayout();
    check(`[${tag}] no document overflow (orders)`, ordersM.docOverflow <= 1, ordersM.docOverflow);
    check(`[${tag}] no admin-root overflow (orders)`, ordersM.rootOverflow <= 1, ordersM.rootOverflow);
    if (vp.table === 'cards') {
      check(`[${tag}] order rows become cards`, ordersM.rowDisplay === 'block', ordersM.rowDisplay);
    }

    await openTab('Settings');
    await page.locator('.settings-grid').waitFor();
    const settingsM = await measureLayout();
    check(`[${tag}] no document overflow (settings)`, settingsM.docOverflow <= 1, settingsM.docOverflow);
    check(`[${tag}] no admin-root overflow (settings)`, settingsM.rootOverflow <= 1, settingsM.rootOverflow);
  }

  // ── modal bottom-sheet on phones, centered dialog on desktop ─────────────
  await page.setViewportSize({ width: 390, height: 844 });
  await page.waitForTimeout(150);
  await openTab('Keys');
  await page.locator('.keys-panel').waitFor();
  await page.getByRole('button', { name: 'Generate Keys' }).click();
  await page.locator('.gen-dialog').waitFor();
  await page.waitForTimeout(280);
  const modalMobile = (await measureLayout()).modal;
  check(
    'mobile dialog is a bottom sheet',
    Boolean(modalMobile) &&
      ['flex-end', 'flow-end'].includes(modalMobile.align) &&
      modalMobile.topRadius === '20px' &&
      modalMobile.bottomRadius === '0px' &&
      Math.abs(modalMobile.bottom - modalMobile.vh) <= 2 &&
      modalMobile.width <= modalMobile.vw + 1 &&
      modalMobile.width >= modalMobile.vw - 2 &&
      modalMobile.bodyOverflow === 'hidden',
    modalMobile,
  );
  await page.keyboard.press('Escape');
  await page.locator('.gen-dialog').waitFor({ state: 'detached' });
  check('escape closes generate dialog + unlocks scroll', (await page.evaluate(() => document.body.style.overflow)) !== 'hidden');

  await page.setViewportSize({ width: 1360, height: 1000 });
  await page.waitForTimeout(150);
  await page.getByRole('button', { name: 'Generate Keys' }).click();
  await page.locator('.gen-dialog').waitFor();
  await page.waitForTimeout(280);
  const modalDesktop = (await measureLayout()).modal;
  check(
    'desktop dialog is centered card',
    Boolean(modalDesktop) &&
      ['center', 'anchor-center'].includes(modalDesktop.align) &&
      modalDesktop.bottomRadius === '16px' &&
      modalDesktop.width <= 461 &&
      modalDesktop.left > 0 &&
      modalDesktop.bottom < modalDesktop.vh &&
      modalDesktop.right <= modalDesktop.vw + 1,
    modalDesktop,
  );
  await page.keyboard.press('Escape');
  await page.locator('.gen-dialog').waitFor({ state: 'detached' });

  // Clear (enabled after a page reload)
  await page.getByRole('button', { name: 'Clear' }).click();
  await page.locator('.admin-workspace').waitFor({ state: 'detached' });
  check('clear locks workspace', (await page.locator('.admin-workspace').count()) === 0);
  check('clear empties token input', (await page.locator('#token').inputValue()) === '');

  // mobile locked screen fits as well
  await page.setViewportSize({ width: 360, height: 780 });
  await page.waitForTimeout(180);
  const lockedM = await measureLayout();
  check('mobile locked screen has no overflow', lockedM.docOverflow <= 1 && lockedM.rootOverflow <= 1, {
    doc: lockedM.docOverflow,
    root: lockedM.rootOverflow,
  });
  check('mobile locked input uses 16px font', lockedM.inputFont === '16px', lockedM.inputFont);
  await shot('09-mobile-locked-360');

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
