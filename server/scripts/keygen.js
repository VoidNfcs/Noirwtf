#!/usr/bin/env node
// Offline key generator — inserts directly into the same NeonDB PostgreSQL database the API uses.
//
//   npm run keygen
//   npm run keygen -- --count 10
//   npm run keygen -- --count 5 --days 30 --note "wave 1"
//   npm run keygen -- --list 20
//
// Flags:
//   -n, --count <n>     number of keys to create (default 1, max 1000)
//   -d, --days <n>      expiry in days from now (default: never)
//       --note <text>   free-form note stored with the key
//       --list [n]      list the newest n keys (default 20) instead of creating
//       --json          print machine-readable JSON
//   -h, --help          show this help

import { query } from '../src/lib/db.js';
import { generateKey } from '../src/lib/keys.js';

function usage() {
  console.log(`Usage: npm run keygen -- [options]

  -n, --count <n>     number of keys to create (default 1, max 1000)
  -d, --days <n>      expiry in days from now (default: never)
      --note <text>   free-form note stored with the key
      --list [n]      list the newest n keys (default 20) instead of creating
      --json          print machine-readable JSON
  -h, --help          show this help`);
}

function fail(message) {
  console.error(`error: ${message}`);
  console.error('run "npm run keygen -- --help" for usage');
  process.exit(1);
}

function parseArgs(argv) {
  const opts = { count: 1, days: null, note: null, list: null, json: false, help: false };

  for (let i = 0; i < argv.length; i++) {
    const arg = argv[i];
    const next = () => {
      const v = argv[++i];
      if (v === undefined) fail(`missing value for ${arg}`);
      return v;
    };

    switch (arg) {
      case '-h':
      case '--help':
        opts.help = true;
        break;
      case '-n':
      case '--count':
        opts.count = Number(next());
        break;
      case '-d':
      case '--days':
        opts.days = Number(next());
        break;
      case '--note':
        opts.note = next();
        break;
      case '--json':
        opts.json = true;
        break;
      case '--list':
        opts.list = argv[i + 1] !== undefined && !argv[i + 1].startsWith('-')
          ? Number(argv[++i])
          : 20;
        break;
      default:
        fail(`unknown argument "${arg}"`);
    }
  }

  if (opts.count !== null && (!Number.isInteger(opts.count) || opts.count < 1 || opts.count > 1000)) {
    fail('--count must be an integer between 1 and 1000');
  }
  if (opts.days !== null && (!Number.isFinite(opts.days) || opts.days <= 0)) {
    fail('--days must be a positive number');
  }
  if (opts.list !== null && (!Number.isInteger(opts.list) || opts.list < 1 || opts.list > 1000)) {
    fail('--list must be an integer between 1 and 1000');
  }

  return opts;
}

async function printList(limit, json) {
  const result = await query(
    `SELECT "key", hwid, note, banned, expires_at, created_at
       FROM keys ORDER BY id DESC LIMIT $1`,
    [limit],
  );
  const rows = result.rows;

  if (json) {
    console.log(JSON.stringify({ count: rows.length, data: rows }, null, 2));
    return;
  }
  if (!rows.length) {
    console.log('(no keys yet)');
    return;
  }

  for (const row of rows) {
    const state = row.banned ? 'revoked' : row.hwid ? 'bound' : 'unused';
    const expiry = row.expires_at ?? '-';
    console.log(`${row.key}  ${state.padEnd(7)}  expires=${expiry}  hwid=${row.hwid ?? '-'}`);
  }
}

async function createKeys({ count, days, note }, json) {
  const expiresAt = days == null ? null : new Date(Date.now() + days * 86_400_000).toISOString();

  const keys = [];
  const { getClient } = await import('../src/lib/db.js');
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
      keys.push(key);
    }
    await client.query('COMMIT');
  } catch (err) {
    await client.query('ROLLBACK');
    throw err;
  } finally {
    client.release();
  }

  if (json) {
    console.log(JSON.stringify({ count: keys.length, keys, expires_at: expiresAt, note }, null, 2));
  } else {
    for (const key of keys) console.log(key);
    if (days != null) console.error(`(expires in ${days} day(s): ${expiresAt})`);
  }
}

const opts = parseArgs(process.argv.slice(2));

if (opts.help) {
  usage();
} else if (opts.list !== null) {
  await printList(opts.list, opts.json);
} else {
  await createKeys(opts, opts.json);
}

// The pg pool keeps sockets open, so exit explicitly once the work is done.
const { pool } = await import('../src/lib/db.js');
await pool.end();

