// End-to-end smoke test: runs a production Next.js build/start on random
// ports against NeonDB, exercises every endpoint and asserts responses.
//
//   npm test            (reuses an existing .next build if present)
//   npm run build && npm test
//
import { spawn } from 'node:child_process';
import { createServer } from 'node:http';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';
import { randomBytes } from 'node:crypto';
import assert from 'node:assert/strict';

const SERVER_ROOT = join(dirname(fileURLToPath(import.meta.url)), '..');
const MOCK_PORT = 30000 + Math.floor(Math.random() * 10000);
const PREMKU_PORT = MOCK_PORT + 1;
const MOCK_BASE = `http://127.0.0.1:${MOCK_PORT}`;
const PREMKU_BASE = `http://127.0.0.1:${PREMKU_PORT}`;
const TOKEN = `test-${randomBytes(8).toString('hex')}`;
// Keep the rate limit high enough for the happy-path calls, then tighten it.
const RATE_LIMIT_MAX = process.env.SMOKE_RATE_LIMIT_MAX || '100';

const ADMIN = { 'x-admin-token': TOKEN, 'content-type': 'application/json' };
const JSON_HEADERS = { 'content-type': 'application/json' };

async function send(base, method, path, { headers = {}, body, raw } = {}) {
  const res = await fetch(base + path, {
    method,
    headers,
    body: raw !== undefined ? raw : body !== undefined ? JSON.stringify(body) : undefined,
  });
  const text = await res.text();
  let json;
  try {
    json = JSON.parse(text);
  } catch {
    json = { _raw: text };
  }
  return { status: res.status, json, headers: res.headers };
}

function request(method, path, opts) {
  return send(MOCK_BASE, method, path, opts);
}

function premkuRequest(method, path, opts) {
  return send(PREMKU_BASE, method, path, opts);
}

let passed = 0;
function ok(name, cond, detail) {
  if (!cond) {
    console.error(`FAIL  ${name}`);
    if (detail !== undefined) console.error('      ', JSON.stringify(detail));
    process.exitCode = 1;
    throw new Error(`assertion failed: ${name}`);
  }
  passed++;
  console.log(`ok    ${name}`);
}

async function waitForHealth(base, child, logRef, timeoutMs = 60000) {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    if (child.exitCode !== null) throw new Error(`server exited early (code ${child.exitCode})\n${logRef.text}`);
    try {
      const res = await fetch(`${base}/health`);
      if (res.ok) return res.json();
    } catch {
      // not up yet
    }
    await new Promise((r) => setTimeout(r, 200));
  }
  throw new Error('server did not become healthy in time');
}

function startNextServer(port, env, logRef) {
  const child = spawn(
    process.execPath,
    [join(SERVER_ROOT, 'node_modules', 'next', 'dist', 'bin', 'next'), 'start', '-p', String(port)],
    {
      cwd: SERVER_ROOT,
      env: {
        ...process.env,
        NODE_ENV: 'production',
        PORT: String(port),
        ADMIN_TOKEN: TOKEN,
        CORS_ORIGIN: '',
        RATE_LIMIT_MAX,
        RATE_LIMIT_WINDOW_MS: '60000',
        ...env,
      },
      stdio: ['ignore', 'pipe', 'pipe'],
    },
  );
  child.stdout.on('data', (d) => (logRef.text += d));
  child.stderr.on('data', (d) => (logRef.text += d));
  return child;
}

function stopChild(child) {
  return new Promise((resolve) => {
    if (!child || child.exitCode !== null) return resolve();
    const timer = setTimeout(() => {
      try {
        child.kill('SIGKILL');
      } catch {
        // already gone
      }
      resolve();
    }, 3000);
    child.once('exit', () => {
      clearTimeout(timer);
      resolve();
    });
    try {
      child.kill();
    } catch {
      clearTimeout(timer);
      resolve();
    }
  });
}

// ── Fake Premku gateway (used by phase 2) ────────────────────────────────────
const FAKE_KEY = `pk-test-${randomBytes(6).toString('hex')}`;
const deposits = new Map();
let invoiceSeq = 0;
let fakeFailPay = false;
let fakeFailStatus = false;
let fakeFailCancel = false;

const fakeGateway = createServer(async (req, res) => {
  const sendJson = (status, payload) => {
    res.writeHead(status, { 'content-type': 'application/json' });
    res.end(JSON.stringify(payload));
  };
  let raw = '';
  for await (const chunk of req) raw += chunk;
  let body = {};
  try {
    body = JSON.parse(raw || '{}');
  } catch {
    body = {};
  }

  if (body.api_key !== FAKE_KEY) {
    return sendJson(200, { success: false, message: 'API Key / IP Invalid' });
  }

  if (req.method === 'POST' && req.url === '/pay') {
    if (fakeFailPay) return sendJson(200, { success: false, message: 'Gateway sedang gangguan.' });
    const amount = Number(body.amount);
    if (!Number.isInteger(amount) || amount <= 0) {
      return sendJson(200, { success: false, message: 'Nominal tidak valid.' });
    }
    invoiceSeq += 1;
    const invoice = `ORDTEST${String(invoiceSeq).padStart(4, '0')}`;
    const kodeUnik = 100 + invoiceSeq;
    const dep = {
      invoice,
      amount_req: amount,
      kode_unik: kodeUnik,
      total_bayar: amount + kodeUnik,
      status: 'pending',
      statusChecks: 0,
      qr_raw: `000201MOCK${invoice}`,
      qr_image:
        'data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==',
    };
    deposits.set(invoice, dep);
    return sendJson(200, {
      success: true,
      message: 'Deposit created successfully.',
      data: {
        invoice,
        amount_req: dep.amount_req,
        kode_unik: dep.kode_unik,
        total_bayar: dep.total_bayar,
        qr_image: dep.qr_image,
        qr_raw: dep.qr_raw,
        expired_in: 'Silakan bayar sebelum expired.',
      },
    });
  }

  if (req.method === 'POST' && req.url === '/pay_status') {
    if (fakeFailStatus) return sendJson(200, { success: false, message: 'Gateway sedang gangguan.' });
    const dep = deposits.get(String(body.invoice || ''));
    if (!dep) return sendJson(200, { success: false, message: 'Transaksi tidak ditemukan.' });
    dep.statusChecks += 1;
    const messages = {
      pending: 'Transaksi Pending',
      success: 'Transaksi Sukses',
      expired: 'Transaksi Expired',
      canceled: 'Transaksi Dibatalkan',
    };
    return sendJson(200, {
      success: true,
      message: messages[dep.status] || 'Transaksi',
      data: {
        invoice: dep.invoice,
        status: dep.status,
        total_bayar: dep.total_bayar,
        ...(dep.status === 'pending' ? { qr_raw: dep.qr_raw } : {}),
      },
    });
  }

  if (req.method === 'POST' && req.url === '/cancel_pay') {
    if (fakeFailCancel) return sendJson(500, { success: false, message: 'Internal error' });
    const dep = deposits.get(String(body.invoice || ''));
    if (!dep) return sendJson(200, { success: false, message: 'Transaksi tidak ditemukan.' });
    if (dep.status !== 'pending') {
      return sendJson(200, { success: false, message: `Deposit ${dep.status} tidak bisa dibatalkan.` });
    }
    dep.status = 'canceled';
    return sendJson(200, {
      success: true,
      message: 'Deposit berhasil dibatalkan.',
      data: { invoice: dep.invoice, status_old: 'pending', status_new: 'canceled' },
    });
  }

  return sendJson(404, { success: false, message: 'Not found' });
});

const mockLog = { text: '' };
const premkuLog = { text: '' };
let mockChild = null;
let premkuChild = null;
let gatewayListening = false;

async function cleanup() {
  // Clean up test data and restore the few settings/plans the tests mutate.
  try {
    const { query, pool } = await import('../src/lib/db.js');
    await query('DELETE FROM keys WHERE "key" LIKE $1', ['NOIR-%']);
    await query('DELETE FROM orders');
    await query('DELETE FROM trials');
    await query(
      `INSERT INTO settings (name, value) VALUES ('trial_hours', '1'), ('download_file', 'noir.zip')
       ON CONFLICT (name) DO UPDATE SET value = EXCLUDED.value`,
    );
    await query(
      `UPDATE plans SET price_idr = CASE code
         WHEN '1d' THEN 5000 WHEN '7d' THEN 25000 WHEN '30d' THEN 75000
         ELSE price_idr END`,
    );
    await pool.end();
  } catch {
    // ignore cleanup errors
  }
}

// Pre-clean: trial rows are keyed by client IP and the local client has no
// forwarded header (ip = 'unknown'), so a single stale row — from a crashed
// run or a manual claim against the shared NeonDB — would make the trial
// check answer 409 before the test ever gets there.
try {
  const { query } = await import('../src/lib/db.js');
  await query('DELETE FROM trials');
} catch {
  // ignore; the test itself will report DB problems
}

try {
  // ══ Phase 1: mock QRIS mode (PREMKU_API_KEY empty) ═════════════════════════
  mockChild = startNextServer(
    MOCK_PORT,
    {
      PREMKU_API_KEY: '',
      PREMKU_API_BASE_URL: '',
      CORS_ORIGIN: 'https://allowed.example',
      ADMIN_AUTH_MAX_FAILURES: '3',
      ADMIN_AUTH_WINDOW_MS: '60000',
    },
    mockLog,
  );

  const health = await waitForHealth(MOCK_BASE, mockChild, mockLog);
  ok('health responds', health.success === true && health.status === 'ok', health);
  ok('health reports admin enabled', health.admin_enabled === true, health);
  ok('health reports rate limit on', health.rate_limit === true, health);
  ok('health reports mock provider without key', health.payment_provider === 'mock', health);

  // ── auth / admin guard ────────────────────────────────────────────────────
  let r = await request('GET', '/api/v1/admin/keys');
  ok(
    'admin without token → 401 + no-store',
    r.status === 401 &&
      r.json.code === 'unauthorized' &&
      (r.headers.get('cache-control') || '').includes('no-store'),
    { status: r.status, code: r.json.code, cc: r.headers.get('cache-control') },
  );

  r = await request('GET', '/api/v1/admin/keys', { headers: { 'x-admin-token': 'wrong' } });
  ok('admin wrong token → 401', r.status === 401, r);

  r = await request('GET', '/api/v1/admin/keys', {
    headers: { authorization: `Bearer ${TOKEN}` },
  });
  ok('admin bearer token accepted', r.status === 200 && r.json.success === true, r);

  // Admin surface is private: never cached, never exposed through CORS.
  r = await request('GET', '/api/v1/admin/keys', {
    headers: { ...ADMIN, origin: 'https://allowed.example' },
  });
  ok(
    'admin GET sends Cache-Control: no-store',
    r.status === 200 && (r.headers.get('cache-control') || '').includes('no-store'),
    r.headers.get('cache-control'),
  );
  ok(
    'admin GET never sends CORS headers even for allowed origin',
    r.headers.get('access-control-allow-origin') === null,
    r.headers.get('access-control-allow-origin'),
  );

  r = await request('OPTIONS', '/api/v1/admin/keys', {
    headers: { origin: 'https://allowed.example', 'access-control-request-method': 'POST' },
  });
  ok(
    'admin OPTIONS → 204 without CORS headers',
    r.status === 204 && r.headers.get('access-control-allow-origin') === null,
    { status: r.status, acao: r.headers.get('access-control-allow-origin') },
  );

  r = await request('OPTIONS', '/api/v1/validate', {
    headers: { origin: 'https://allowed.example', 'access-control-request-method': 'POST' },
  });
  ok(
    'public OPTIONS keeps CORS for allowed origin',
    r.status === 204 && r.headers.get('access-control-allow-origin') === 'https://allowed.example',
    { status: r.status, acao: r.headers.get('access-control-allow-origin') },
  );

  r = await request('GET', '/api/v1/admin/demo-token');
  ok(
    'demo-token 404 in production (no-store)',
    r.status === 404 &&
      r.json.code === 'not_found' &&
      (r.headers.get('cache-control') || '').includes('no-store'),
    { status: r.status, body: r.json, cc: r.headers.get('cache-control') },
  );

  // Failed token attempts are throttled per IP (429 + Retry-After).
  const wrongIpHeaders = { 'x-admin-token': 'wrong', 'x-forwarded-for': '198.51.100.77' };
  const failedTries = [];
  for (let i = 0; i < 3; i++) {
    failedTries.push(await request('GET', '/api/v1/admin/keys', { headers: wrongIpHeaders }));
  }
  ok(
    'admin failed attempts → 401 before limit',
    failedTries.every((x) => x.status === 401 && x.json.code === 'unauthorized'),
    failedTries.map((x) => x.status),
  );
  r = await request('GET', '/api/v1/admin/keys', { headers: wrongIpHeaders });
  ok(
    'admin failed attempts → 429 rate_limited',
    r.status === 429 && r.json.code === 'rate_limited',
    { status: r.status, body: r.json },
  );
  ok(
    'admin 429 has Retry-After + no-store',
    Number(r.headers.get('retry-after')) >= 1 &&
      (r.headers.get('cache-control') || '').includes('no-store'),
    { retry: r.headers.get('retry-after'), cc: r.headers.get('cache-control') },
  );
  r = await request('GET', '/api/v1/admin/keys', {
    headers: { ...ADMIN, 'x-forwarded-for': '198.51.100.77' },
  });
  ok('rate-limited IP stays blocked even with a valid token', r.status === 429, r.status);

  // ── generate + list ───────────────────────────────────────────────────────
  r = await request('POST', '/api/v1/admin/keys', {
    headers: ADMIN,
    body: { count: 2, duration_days: 30, note: 'smoke test' },
  });
  ok('generate 2 keys → 201', r.status === 201 && r.json.data.count === 2, r);
  const [key, key2] = r.json.data.keys;
  ok('keys match NOIR-XXXX-XXXX', /^NOIR-[A-Z0-9]{4}-[A-Z0-9]{4}$/.test(key), key);
  ok('generated key has expiry', typeof r.json.data.expires_at === 'string', r.json.data);

  r = await request('GET', '/api/v1/admin/keys?limit=10', { headers: ADMIN });
  ok('list keys returns total', r.status === 200 && r.json.total >= 2, r);

  r = await request('GET', `/api/v1/admin/keys/${key}`, { headers: ADMIN });
  ok('get key by key', r.status === 200 && r.json.data.key === key, r);

  r = await request('POST', '/api/v1/admin/keys', { headers: ADMIN, body: { count: 0 } });
  ok('generate count=0 → 400', r.status === 400 && r.json.code === 'bad_count', r);

  r = await request('POST', '/api/v1/admin/keys', { headers: ADMIN, body: { count: 2, duration_days: 0 } });
  ok('generate invalid duration → 400', r.status === 400 && r.json.code === 'bad_duration', r);

  r = await request('POST', '/api/v1/admin/keys', { headers: ADMIN, body: { count: 1.5 } });
  ok('generate non-integer count → 400 bad_count', r.status === 400 && r.json.code === 'bad_count', r);

  r = await request('POST', '/api/v1/admin/keys', {
    headers: ADMIN,
    body: { count: 1, duration_days: -1 },
  });
  ok('generate negative duration → 400 bad_duration', r.status === 400 && r.json.code === 'bad_duration', r);

  r = await request('POST', '/api/v1/admin/keys', { headers: ADMIN, raw: '[]' });
  ok(
    'admin non-object JSON body → 400 invalid_body + no-store',
    r.status === 400 &&
      r.json.code === 'invalid_body' &&
      (r.headers.get('cache-control') || '').includes('no-store'),
    { status: r.status, body: r.json, cc: r.headers.get('cache-control') },
  );

  r = await request('POST', '/api/v1/admin/keys', { headers: ADMIN, raw: '{broken' });
  ok(
    'admin malformed JSON → 400 invalid_json + no-store',
    r.status === 400 &&
      r.json.code === 'invalid_json' &&
      (r.headers.get('cache-control') || '').includes('no-store'),
    { status: r.status, body: r.json, cc: r.headers.get('cache-control') },
  );

  // ── validate ──────────────────────────────────────────────────────────────
  const hwidA = 'smoke-hwid-aaaa1111';
  const hwidB = 'smoke-hwid-bbbb2222';

  r = await request('POST', '/api/v1/validate', {
    headers: JSON_HEADERS,
    body: { key, hwid: hwidA },
  });
  ok('validate binds key to hwid', r.status === 200 && r.json.success === true, r);
  ok('validate returns bound hwid', r.json.data.hwid === hwidA, r.json);

  r = await request('POST', '/api/v1/validate', {
    headers: JSON_HEADERS,
    body: { key: key.toLowerCase(), hwid: hwidA },
  });
  ok('lowercase key accepted on same hwid', r.json.success === true, r);

  r = await request('POST', '/api/v1/validate', {
    headers: JSON_HEADERS,
    body: { key, hwid: hwidB },
  });
  ok('different hwid → 403 hwid_mismatch', r.status === 403 && r.json.code === 'hwid_mismatch', r);

  r = await request('POST', '/api/v1/validate', {
    headers: JSON_HEADERS,
    body: { key: 'NOPE-0000-0000', hwid: hwidA },
  });
  ok('unknown key → invalid_key', r.json.success === false && r.json.code === 'invalid_key', r);

  r = await request('POST', '/api/v1/validate', {
    headers: JSON_HEADERS,
    body: { key: 'garbage', hwid: hwidA },
  });
  ok('bad key format → invalid_key', r.json.code === 'invalid_key', r);

  r = await request('POST', '/api/v1/validate', {
    headers: JSON_HEADERS,
    body: { key, hwid: 'short' },
  });
  ok('short hwid → 400 bad_hwid', r.status === 400 && r.json.code === 'bad_hwid', r);

  r = await request('POST', '/api/v1/validate', { headers: JSON_HEADERS, body: { key } });
  ok('missing hwid → 400 bad_request', r.status === 400 && r.json.code === 'bad_request', r);

  // ── revoke / unrevoke / reset / patch / delete ────────────────────────────
  r = await request('POST', `/api/v1/admin/keys/${key}/revoke`, { headers: ADMIN });
  ok('revoke → banned true', r.status === 200 && r.json.data.banned === true, r);

  r = await request('POST', '/api/v1/validate', {
    headers: JSON_HEADERS,
    body: { key, hwid: hwidA },
  });
  ok('revoked key → 403 banned', r.status === 403 && r.json.code === 'banned', r);

  r = await request('POST', `/api/v1/admin/keys/${key}/unrevoke`, { headers: ADMIN });
  ok('unrevoke → banned false', r.status === 200 && r.json.data.banned === false, r);

  r = await request('POST', '/api/v1/validate', {
    headers: JSON_HEADERS,
    body: { key, hwid: hwidA },
  });
  ok('unrevoked key validates again', r.json.success === true, r);

  r = await request('POST', `/api/v1/admin/keys/${key}/reset-hwid`, { headers: ADMIN });
  ok('reset-hwid → hwid null', r.status === 200 && r.json.data.hwid === null, r);

  r = await request('POST', '/api/v1/validate', {
    headers: JSON_HEADERS,
    body: { key, hwid: hwidB },
  });
  ok('after reset-hwid new machine binds', r.json.success === true && r.json.data.hwid === hwidB, r);

  r = await request('PATCH', `/api/v1/admin/keys/${key}`, {
    headers: ADMIN,
    body: { note: 'patched', duration_days: 1 },
  });
  ok('patch note + duration', r.status === 200 && r.json.data.note === 'patched', r);

  r = await request('PATCH', `/api/v1/admin/keys/${key}`, { headers: ADMIN, body: {} });
  ok('patch nothing → 400', r.status === 400 && r.json.code === 'nothing_to_update', r);

  r = await request('DELETE', `/api/v1/admin/keys/${key2}`, { headers: ADMIN });
  ok('delete key', r.status === 200 && r.json.success === true, r);

  r = await request('POST', '/api/v1/validate', {
    headers: JSON_HEADERS,
    body: { key: key2, hwid: hwidA },
  });
  ok('deleted key → invalid_key', r.json.code === 'invalid_key', r);

  // ── misc ──────────────────────────────────────────────────────────────────
  r = await request('GET', '/does-not-exist');
  ok('unknown route → 404 json', r.status === 404 && r.json.code === 'not_found', r);

  r = await request('POST', '/api/v1/validate', {
    headers: JSON_HEADERS,
    raw: '{not json',
  });
  ok('malformed JSON → 400 invalid_json', r.status === 400 && r.json.code === 'invalid_json', r);

  r = await request('GET', '/admin', { headers: { accept: 'text/html' } });
  ok('admin page served', r.status === 200 && r.json._raw.includes('license admin'), r.status);
  ok(
    'admin page renders dashboard shell',
    r.json._raw.includes('admin-root') && r.json._raw.includes('Admin token'),
    r.status,
  );
  const forbiddenAdmin = [
    'Paste Sample Token',
    'Admin endpoints are protected',
    'server/.env',
    'ADMIN_TOKEN',
    '/.env',
  ];
  const leakedAdmin = forbiddenAdmin.filter((s) => r.json._raw.includes(s));
  ok('admin page has no forbidden/secret hints', leakedAdmin.length === 0, leakedAdmin);
  ok(
    'admin page security headers',
    /no-store/.test(r.headers.get('cache-control') || '') &&
      /noindex/.test(r.headers.get('x-robots-tag') || '') &&
      r.headers.get('x-frame-options') === 'DENY' &&
      r.headers.get('x-content-type-options') === 'nosniff' &&
      r.headers.get('referrer-policy') === 'no-referrer',
    {
      cc: r.headers.get('cache-control'),
      robots: r.headers.get('x-robots-tag'),
      frame: r.headers.get('x-frame-options'),
      nosniff: r.headers.get('x-content-type-options'),
      referrer: r.headers.get('referrer-policy'),
    },
  );

  r = await request('GET', '/api/v1/admin/demo-token');
  ok(
    'demo-token disabled in production → 404',
    r.status === 404 && r.json.code === 'not_found' && /no-store/.test(r.headers.get('cache-control') || ''),
    r,
  );

  // ── storefront: landing, trial per IP, checkout → mock pay, download ──────
  r = await request('GET', '/', { headers: { accept: 'text/html' } });
  ok('landing page served', r.status === 200 && r.json._raw.includes('Price list'), r.status);

  r = await request('POST', '/api/trial', { headers: JSON_HEADERS });
  ok('trial issues a key → 201', r.status === 201 && /^NOIR-/.test(r.json.data?.key), r);
  const trialKey = r.json.data?.key;
  ok('trial key expires in ~1h', Date.parse(r.json.data.expires_at) - Date.now() <= 3_600_000, r.json);

  r = await request('POST', '/api/trial', { headers: JSON_HEADERS });
  ok('second trial from same IP → 409 trial_used', r.status === 409 && r.json.code === 'trial_used', r);

  r = await request('GET', `/api/v1/admin/keys/${trialKey}`, { headers: ADMIN });
  ok('trial key has source=trial', r.json.data?.source === 'trial', r.json);

  r = await request('GET', '/api/v1/admin/plans', { headers: ADMIN });
  ok('plans seeded (3)', r.status === 200 && r.json.data.length >= 3, r);
  const plan = r.json.data.find((p) => p.code === '7d');

  r = await request('PATCH', `/api/v1/admin/plans/${plan.id}`, { headers: ADMIN, body: { price_idr: -5 } });
  ok('plan rejects negative price', r.status === 400 && r.json.code === 'bad_price', r);

  r = await request('PATCH', `/api/v1/admin/plans/${plan.id}`, { headers: ADMIN, body: { name: '   ' } });
  ok('plan rejects empty name', r.status === 400 && r.json.code === 'bad_name', r);

  r = await request('PATCH', `/api/v1/admin/plans/${plan.id}`, { headers: ADMIN, body: { duration_days: 0 } });
  ok('plan rejects zero duration', r.status === 400 && r.json.code === 'bad_duration', r);

  r = await request('PATCH', `/api/v1/admin/plans/${plan.id}`, { headers: ADMIN, body: {} });
  ok('plan empty patch → 400 nothing_to_update', r.status === 400 && r.json.code === 'nothing_to_update', r);

  r = await request('PATCH', `/api/v1/admin/plans/${plan.id}`, { headers: ADMIN, body: { price_idr: 12345 } });
  ok('plan price update', r.status === 200 && r.json.data.price_idr === 12345, r);

  r = await request('POST', '/api/checkout', { headers: JSON_HEADERS, body: { plan_id: plan.id } });
  ok('checkout → 201 pending order', r.status === 201 && r.json.data.status === 'pending', r);
  ok('mock checkout uses mock provider', r.json.data?.provider === 'mock', r.json);
  const orderId = r.json.data?.order_id;
  ok('checkout uses current price', r.json.data?.amount_idr === 12345, r);

  r = await request('POST', '/api/checkout', { headers: JSON_HEADERS, body: { plan_id: 99999 } });
  ok('checkout unknown plan → 400', r.status === 400 && r.json.code === 'bad_plan', r);

  r = await request('GET', `/api/mock-pay?order_id=${orderId}`);
  ok('read pending order', r.status === 200 && r.json.data.status === 'pending', r);

  r = await request('POST', '/api/mock-pay', { headers: JSON_HEADERS, body: { order_id: orderId } });
  ok('mock pay → paid + key', r.json.data?.status === 'paid' && /^NOIR-/.test(r.json.data.key.key), r);
  const orderKey = r.json.data.key.key;

  r = await request('POST', '/api/mock-pay', { headers: JSON_HEADERS, body: { order_id: orderId } });
  ok('mock pay is idempotent', r.json.data?.key?.key === orderKey, r);

  r = await request('POST', '/api/v1/validate', { headers: JSON_HEADERS, body: { key: orderKey, hwid: 'smoke-hwid-order-33' } });
  ok('order key validates', r.json.success === true, r);

  r = await request('POST', '/api/orders/sync', { headers: JSON_HEADERS, body: { order_id: orderId } });
  ok('sync works for mock order too', r.status === 200 && r.json.data?.status === 'paid', r);

  r = await request('GET', '/api/v1/admin/orders', { headers: ADMIN });
  ok('admin lists orders', r.status === 200 && r.json.total >= 1, r);

  r = await request('GET', '/api/v1/admin/orders?status=paid', { headers: ADMIN });
  ok('admin lists orders filtered by status', r.status === 200 && r.json.total >= 1 && r.json.data.every((o) => o.status === 'paid'), r);

  r = await request('POST', '/api/checkout', { headers: JSON_HEADERS, body: { plan_id: plan.id } });
  const cancelId = r.json.data.order_id;
  r = await request('DELETE', `/api/v1/admin/orders/${cancelId}`, { headers: ADMIN });
  ok('admin cancels pending order', r.status === 200 && r.json.data.status === 'canceled', r);

  r = await request('POST', '/api/checkout', { headers: JSON_HEADERS, body: { plan_id: plan.id } });
  const buyerCancelId = r.json.data.order_id;
  r = await request('POST', '/api/orders/cancel', { headers: JSON_HEADERS, body: { order_id: buyerCancelId } });
  ok('buyer cancels pending mock order', r.status === 200 && r.json.data?.status === 'canceled', r);
  r = await request('POST', '/api/orders/cancel', { headers: JSON_HEADERS, body: { order_id: buyerCancelId } });
  ok('cancel non-pending order → 409', r.status === 409 && r.json.code === 'order_not_pending', r);
  r = await request('POST', '/api/orders/cancel', { headers: JSON_HEADERS, body: { order_id: 'NR-000000-NOPE' } });
  ok('cancel unknown order → 404', r.status === 404 && r.json.code === 'not_found', r);

  r = await request('GET', '/api/v1/admin/settings', { headers: ADMIN });
  ok('settings readable', r.status === 200 && r.json.data.trial_hours === '1', r);

  r = await request('PATCH', '/api/v1/admin/settings', { headers: ADMIN, body: { trial_hours: 'abc' } });
  ok(
    'settings rejects invalid trial_hours',
    r.status === 400 && r.json.code === 'invalid_settings' && Boolean(r.json.errors?.trial_hours),
    r,
  );

  r = await request('PATCH', '/api/v1/admin/settings', { headers: ADMIN, body: { trial_hours: '0.05' } });
  ok(
    'settings rejects trial_hours below minimum',
    r.status === 400 && r.json.code === 'invalid_settings' && Boolean(r.json.errors?.trial_hours),
    r,
  );

  r = await request('PATCH', '/api/v1/admin/settings', { headers: ADMIN, body: { download_file: '../secret.txt' } });
  ok(
    'settings rejects traversal download_file',
    r.status === 400 && r.json.code === 'invalid_settings' && Boolean(r.json.errors?.download_file),
    r,
  );

  r = await request('PATCH', '/api/v1/admin/settings', { headers: ADMIN, body: { store_name: '   ' } });
  ok(
    'settings rejects blank store_name',
    r.status === 400 && r.json.code === 'invalid_settings' && Boolean(r.json.errors?.store_name),
    r,
  );

  r = await request('PATCH', '/api/v1/admin/settings', { headers: ADMIN, body: {} });
  ok('settings empty patch → 400 nothing_to_update', r.status === 400 && r.json.code === 'nothing_to_update', r);

  r = await request('PATCH', '/api/v1/admin/settings', { headers: ADMIN, body: { trial_hours: '2' } });
  ok('settings update', r.status === 200 && r.json.data.trial_hours === '2', r);

  r = await request('PATCH', '/api/v1/admin/settings', { headers: ADMIN, body: { trial_hours: '1' } });
  ok('settings restored (rerun-safe)', r.status === 200 && r.json.data.trial_hours === '1', r);

  r = await fetch(`${MOCK_BASE}/api/download?key=${orderKey}`, { redirect: 'manual' });
  ok(
    'download with valid key redirects to mod file',
    r.status === 302 && r.headers.get('location')?.endsWith('/download/noir.zip'),
    r.status,
  );

  // download_file may be an absolute URL when the mod is hosted off-site.
  r = await request('PATCH', '/api/v1/admin/settings', { headers: ADMIN, body: { download_file: 'https://cdn.example.test/noir.zip' } });
  ok('settings accept remote download URL', r.status === 200 && r.json.data.download_file.startsWith('https://'), r);

  r = await fetch(`${MOCK_BASE}/api/download?key=${orderKey}`, { redirect: 'manual' });
  ok('download redirects to remote URL', r.status === 302 && r.headers.get('location') === 'https://cdn.example.test/noir.zip', r.status);

  r = await request('POST', '/api/download/verify', { headers: JSON_HEADERS, body: { key: orderKey } });
  ok('verify omits file size for remote file', r.status === 200 && r.json.data.file_size === null, r);

  r = await request('PATCH', '/api/v1/admin/settings', { headers: ADMIN, body: { download_file: 'noir.zip' } });
  ok('download_file restored to local file', r.status === 200 && r.json.data.download_file === 'noir.zip', r);

  r = await request('GET', '/api/download?key=NOPE-0000-0000');
  ok('download invalid key → 404', r.status === 404 && r.json.code === 'invalid_key', r);

  r = await fetch(`${MOCK_BASE}/api/download?key=NOPE-0000-0000`, { redirect: 'manual' });
  ok('download invalid key not redirected', r.status === 404, r.status);

  r = await request('GET', '/download', { headers: { accept: 'text/html' } });
  ok(
    'download page served',
    r.status === 200 && r.json._raw.includes('Download mod noir menu'),
    r.status,
  );

  // ── trial disabled (trial_hours = 0) ──────────────────────────────────────
  r = await request('PATCH', '/api/v1/admin/settings', { headers: ADMIN, body: { trial_hours: '0' } });
  ok('settings can disable trial', r.status === 200 && r.json.data.trial_hours === '0', r);

  r = await request('POST', '/api/trial', { headers: JSON_HEADERS });
  ok('trial disabled → 403 trial_disabled', r.status === 403 && r.json.code === 'trial_disabled', r);

  r = await request('GET', '/', { headers: { accept: 'text/html' } });
  const landingOff = r.json._raw || '';
  const trialPromoMarkers = [
    'Coba gratis',
    'Ambil trial',
    'Tersedia trial gratis',
    'Apakah ada trial gratis',
    'Free trial',
    'trial gratis,',
  ];
  const leakedTrial = trialPromoMarkers.filter((s) => landingOff.includes(s));
  ok(
    'landing hides trial promos when disabled',
    r.status === 200 && leakedTrial.length === 0,
    leakedTrial,
  );
  ok('landing promo still renders (price list)', landingOff.includes('Price list'), r.status);

  r = await request('GET', '/download', { headers: { accept: 'text/html' } });
  ok(
    'download page hides trial mention when disabled',
    r.status === 200 && !r.json._raw.includes('trial gratis'),
    r.status,
  );

  r = await request('PATCH', '/api/v1/admin/settings', { headers: ADMIN, body: { trial_hours: '1' } });
  ok('settings trial restored after disable test', r.status === 200 && r.json.data.trial_hours === '1', r);

  r = await request('GET', '/', { headers: { accept: 'text/html' } });
  ok(
    'landing shows trial promo when enabled',
    r.status === 200 && r.json._raw.includes('Coba gratis') && r.json._raw.includes('Ambil trial'),
    r.status,
  );

  r = await request('GET', '/download', { headers: { accept: 'text/html' } });
  ok(
    'download page shows trial mention when enabled',
    r.status === 200 && r.json._raw.includes('trial gratis'),
    r.status,
  );

  // ══ Phase 2: Premku deposit mode (fake gateway) ═══════════════════════════
  await new Promise((resolve) => fakeGateway.listen(0, '127.0.0.1', resolve));
  gatewayListening = true;
  const fakePort = fakeGateway.address().port;
  const fakeBase = `http://127.0.0.1:${fakePort}`;

  premkuChild = startNextServer(
    PREMKU_PORT,
    {
      PREMKU_API_KEY: FAKE_KEY,
      PREMKU_API_BASE_URL: fakeBase,
      PREMKU_SYNC_MIN_INTERVAL_MS: '600',
    },
    premkuLog,
  );

  const phealth = await waitForHealth(PREMKU_BASE, premkuChild, premkuLog);
  ok('premku server health reports premku provider', phealth.success === true && phealth.payment_provider === 'premku', phealth);

  r = await premkuRequest('GET', '/api/v1/admin/plans', { headers: ADMIN });
  const pPlan = r.json.data.find((p) => p.code === '7d');
  ok('premku phase reads plan', r.status === 200 && pPlan.price_idr === 12345, r);

  // Gateway failure while creating a deposit must not create an order.
  fakeFailPay = true;
  r = await premkuRequest('POST', '/api/checkout', { headers: JSON_HEADERS, body: { plan_id: pPlan.id } });
  ok('checkout gateway error → 502', r.status === 502 && r.json.code === 'payment_gateway_error', r);
  fakeFailPay = false;

  r = await premkuRequest('GET', '/api/v1/admin/orders?status=pending', { headers: ADMIN });
  ok('failed checkout leaves no pending premku order', r.status === 200 && r.json.count === 0, r);

  // Create a Premku order and verify deposit QR fields.
  r = await premkuRequest('POST', '/api/checkout', { headers: JSON_HEADERS, body: { plan_id: pPlan.id } });
  ok('premku checkout → 201 pending order', r.status === 201 && r.json.data?.status === 'pending', r);
  const pOrderId = r.json.data.order_id;
  const pInvoice = r.json.data.premku_invoice;
  const pDeposit = deposits.get(pInvoice);
  ok('premku order has provider + invoice', r.json.data.provider === 'premku' && Boolean(pInvoice), r.json.data);
  ok('premku order returns QR image', String(r.json.data.qr_image || '').startsWith('data:image/png;base64,'), r.json.data.qr_image?.slice(0, 40));
  ok(
    'premku total includes unique code',
    pDeposit && r.json.data.payment_total === pPlan.price_idr + pDeposit.kode_unik,
    { total: r.json.data.payment_total, deposit: pDeposit },
  );

  r = await premkuRequest('GET', `/api/mock-pay?order_id=${pOrderId}`);
  ok('read pending premku order includes QR', r.status === 200 && r.json.data.provider === 'premku' && Boolean(r.json.data.qr_image), r);

  r = await premkuRequest('POST', '/api/mock-pay', { headers: JSON_HEADERS, body: { order_id: pOrderId } });
  ok('mock-pay disabled while premku active → 403', r.status === 403 && r.json.code === 'mock_pay_disabled', r);

  r = await premkuRequest('POST', '/api/orders/sync', { headers: JSON_HEADERS, body: { order_id: pOrderId } });
  ok('sync pending premku order stays pending', r.status === 200 && r.json.data?.status === 'pending', r);

  // Let the per-order sync cooldown pass before the next gateway check.
  await new Promise((resolve) => setTimeout(resolve, 700));

  // Gateway reports paid → sync issues key exactly once.
  pDeposit.status = 'success';
  r = await premkuRequest('POST', '/api/orders/sync', { headers: JSON_HEADERS, body: { order_id: pOrderId } });
  ok(
    'sync paid premku order → paid + key',
    r.status === 200 && r.json.data?.status === 'paid' && /^NOIR-/.test(r.json.data?.key?.key || ''),
    r,
  );
  const pOrderKey = r.json.data?.key?.key;

  r = await premkuRequest('POST', '/api/orders/sync', { headers: JSON_HEADERS, body: { order_id: pOrderId } });
  ok('sync paid is idempotent', r.json.data?.key?.key === pOrderKey, r);

  r = await premkuRequest('GET', `/api/v1/admin/keys?q=${encodeURIComponent(pOrderId)}`, { headers: ADMIN });
  ok('sync paid issues exactly one key', r.status === 200 && r.json.total === 1, r);

  // Concurrent sync polls on a paid order must still issue exactly one key.
  r = await premkuRequest('POST', '/api/checkout', { headers: JSON_HEADERS, body: { plan_id: pPlan.id } });
  ok('premku checkout for concurrent sync → 201', r.status === 201 && Boolean(r.json.data?.premku_invoice), r);
  const raceOrderId = r.json.data.order_id;
  const raceDep = deposits.get(r.json.data.premku_invoice);
  raceDep.status = 'success';
  const raceResults = await Promise.all(
    Array.from({ length: 6 }, () =>
      premkuRequest('POST', '/api/orders/sync', { headers: JSON_HEADERS, body: { order_id: raceOrderId } }),
    ),
  );
  const raceKeys = new Set(raceResults.map((x) => x.json.data?.key?.key).filter(Boolean));
  ok(
    'concurrent paid sync returns paid + one shared key to all requests',
    raceResults.every((x) => x.status === 200 && x.json.data?.status === 'paid') && raceKeys.size === 1,
    raceResults.map((x) => ({ status: x.status, key: x.json.data?.key?.key, code: x.json.code })),
  );
  ok('concurrent paid sync calls gateway pay_status once', raceDep.statusChecks === 1, raceDep.statusChecks);
  r = await premkuRequest('GET', `/api/v1/admin/keys?q=${encodeURIComponent(raceOrderId)}`, { headers: ADMIN });
  ok('concurrent paid sync creates exactly one key row', r.status === 200 && r.json.total === 1, r);

  // Reload burst / multiple tabs: rapid syncs hit Premku only once per cooldown.
  r = await premkuRequest('POST', '/api/checkout', { headers: JSON_HEADERS, body: { plan_id: pPlan.id } });
  const burstOrderId = r.json.data.order_id;
  const burstDep = deposits.get(r.json.data.premku_invoice);
  const burstResults = await Promise.all(
    Array.from({ length: 5 }, () =>
      premkuRequest('POST', '/api/orders/sync', { headers: JSON_HEADERS, body: { order_id: burstOrderId } }),
    ),
  );
  ok(
    'parallel polls on pending order share one gateway check',
    burstResults.every((x) => x.status === 200 && x.json.data?.status === 'pending') && burstDep.statusChecks === 1,
    { checks: burstDep.statusChecks, statuses: burstResults.map((x) => x.status) },
  );
  r = await premkuRequest('POST', '/api/orders/sync', { headers: JSON_HEADERS, body: { order_id: burstOrderId } });
  ok(
    'reload within cooldown does not call gateway again',
    r.status === 200 && r.json.data?.status === 'pending' && burstDep.statusChecks === 1,
    { checks: burstDep.statusChecks, r },
  );
  await new Promise((resolve) => setTimeout(resolve, 700));
  r = await premkuRequest('POST', '/api/orders/sync', { headers: JSON_HEADERS, body: { order_id: burstOrderId } });
  ok(
    'sync after cooldown calls gateway again',
    r.status === 200 && r.json.data?.status === 'pending' && burstDep.statusChecks === 2,
    { checks: burstDep.statusChecks, r },
  );
  r = await premkuRequest('DELETE', `/api/v1/admin/orders/${burstOrderId}`, { headers: ADMIN });
  ok('cleanup burst test order via cancel', r.status === 200 && r.json.data?.status === 'canceled', r);

  r = await premkuRequest('POST', '/api/v1/validate', { headers: JSON_HEADERS, body: { key: pOrderKey, hwid: 'smoke-hwid-premku-44' } });
  ok('premku order key validates', r.json.success === true, r);

  r = await premkuRequest('POST', '/api/orders/sync', { headers: JSON_HEADERS, body: { order_id: 'NR-000000-NOPE' } });
  ok('sync unknown order → 404', r.status === 404 && r.json.code === 'not_found', r);

  // Gateway reports expired → order becomes expired without a key.
  r = await premkuRequest('POST', '/api/checkout', { headers: JSON_HEADERS, body: { plan_id: pPlan.id } });
  const expOrderId = r.json.data.order_id;
  const expInvoice = r.json.data.premku_invoice;
  deposits.get(expInvoice).status = 'expired';
  r = await premkuRequest('POST', '/api/orders/sync', { headers: JSON_HEADERS, body: { order_id: expOrderId } });
  ok('sync expired premku order → expired', r.status === 200 && r.json.data?.status === 'expired' && !r.json.data?.key, r);

  // Admin cancels a pending order → cancel_pay is called at the gateway.
  r = await premkuRequest('POST', '/api/checkout', { headers: JSON_HEADERS, body: { plan_id: pPlan.id } });
  const cancelOrderId = r.json.data.order_id;
  const cancelInvoice = r.json.data.premku_invoice;
  r = await premkuRequest('DELETE', `/api/v1/admin/orders/${cancelOrderId}`, { headers: ADMIN });
  ok('admin cancels pending premku order', r.status === 200 && r.json.data?.status === 'canceled', r);
  ok('cancel calls gateway cancel_pay', deposits.get(cancelInvoice)?.status === 'canceled', deposits.get(cancelInvoice));

  // Buyer cancels from the modal prompt → cancel_pay is called at the gateway.
  r = await premkuRequest('POST', '/api/checkout', { headers: JSON_HEADERS, body: { plan_id: pPlan.id } });
  const buyerCancelPremkuId = r.json.data.order_id;
  const buyerCancelPremkuInvoice = r.json.data.premku_invoice;
  r = await premkuRequest('POST', '/api/orders/cancel', { headers: JSON_HEADERS, body: { order_id: buyerCancelPremkuId } });
  ok('buyer cancels pending premku order', r.status === 200 && r.json.data?.status === 'canceled', r);
  ok(
    'buyer cancel calls gateway cancel_pay',
    deposits.get(buyerCancelPremkuInvoice)?.status === 'canceled',
    deposits.get(buyerCancelPremkuInvoice),
  );

  // Buyer cancels just as the payment settled → gateway refuses, order settles paid + key.
  r = await premkuRequest('POST', '/api/checkout', { headers: JSON_HEADERS, body: { plan_id: pPlan.id } });
  const buyerPaidCancelId = r.json.data.order_id;
  const buyerPaidCancelInvoice = r.json.data.premku_invoice;
  deposits.get(buyerPaidCancelInvoice).status = 'success';
  r = await premkuRequest('POST', '/api/orders/cancel', { headers: JSON_HEADERS, body: { order_id: buyerPaidCancelId } });
  ok(
    'buyer cancel on already-paid order settles as paid + key',
    r.status === 200 && r.json.data?.status === 'paid' && /^NOIR-/.test(r.json.data?.key?.key || ''),
    r,
  );
  ok(
    'gateway deposit stays success after buyer cancel refusal',
    deposits.get(buyerPaidCancelInvoice)?.status === 'success',
    deposits.get(buyerPaidCancelInvoice),
  );

  // Admin cancels an order that was already paid at the gateway → sync paid + key.
  r = await premkuRequest('POST', '/api/checkout', { headers: JSON_HEADERS, body: { plan_id: pPlan.id } });
  const paidCancelId = r.json.data.order_id;
  const paidCancelInvoice = r.json.data.premku_invoice;
  deposits.get(paidCancelInvoice).status = 'success';
  r = await premkuRequest('DELETE', `/api/v1/admin/orders/${paidCancelId}`, { headers: ADMIN });
  ok(
    'cancel already-paid premku order settles as paid',
    r.status === 200 && r.json.data?.status === 'paid' && /^NOIR-/.test(r.json.data?.key?.key || ''),
    r,
  );
  ok('gateway deposit remains success', deposits.get(paidCancelInvoice)?.status === 'success', deposits.get(paidCancelInvoice));

  // Gateway status check error → sync returns 502 and order stays pending.
  r = await premkuRequest('POST', '/api/checkout', { headers: JSON_HEADERS, body: { plan_id: pPlan.id } });
  const errOrderId = r.json.data.order_id;
  fakeFailStatus = true;
  r = await premkuRequest('POST', '/api/orders/sync', { headers: JSON_HEADERS, body: { order_id: errOrderId } });
  ok('sync gateway error → 502', r.status === 502 && r.json.code === 'payment_gateway_error', r);
  fakeFailStatus = false;
  r = await premkuRequest('GET', `/api/mock-pay?order_id=${errOrderId}`);
  ok('order stays pending after sync error', r.status === 200 && r.json.data?.status === 'pending', r);

  r = await premkuRequest('DELETE', `/api/v1/admin/orders/${errOrderId}`, { headers: ADMIN });
  ok('cleanup pending premku order via cancel', r.status === 200 && r.json.data?.status === 'canceled', r);

  // Admin orders list exposes method + invoice + payment total without QR blob.
  r = await premkuRequest('GET', '/api/v1/admin/orders?status=paid', { headers: ADMIN });
  const premkuPaidRow = r.json.data?.find((o) => o.order_id === pOrderId);
  ok(
    'admin orders shows premku method metadata',
    r.status === 200 &&
      premkuPaidRow?.provider === 'premku' &&
      premkuPaidRow?.premku_invoice === pInvoice &&
      premkuPaidRow?.payment_total === pDeposit.total_bayar &&
      premkuPaidRow?.qr_image === undefined,
    premkuPaidRow,
  );

  console.log(`\n${passed} checks passed`);
} catch (err) {
  if (process.exitCode !== 1) {
    console.error('\nunexpected error:', err);
    process.exitCode = 1;
  }
  if (mockLog.text.trim()) {
    console.error('\n--- mock server log ---');
    console.error(mockLog.text.trim());
  }
  if (premkuLog.text.trim()) {
    console.error('\n--- premku server log ---');
    console.error(premkuLog.text.trim());
  }
} finally {
  await Promise.all([stopChild(mockChild), stopChild(premkuChild)]);
  if (gatewayListening) {
    fakeGateway.closeAllConnections?.();
    await new Promise((resolve) => fakeGateway.close(resolve));
  }
  await new Promise((r) => setTimeout(r, 300));
  await cleanup();
}

assert.ok(passed > 0 || process.exitCode === 1, 'no checks ran');
