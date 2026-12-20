import { query } from './db.js';

const DEFAULTS = {
  // How long a trial key lives, in hours.
  trial_hours: '1',
  // The Download button target: a file inside public/download/, or an
  // absolute http(s) URL when the file is hosted off-site (too big to ship
  // with this deployment).
  download_file: 'noir.zip',
  // Storefront branding.
  store_name: 'noir',
  store_tagline: 'license store',
};

export async function getSetting(name) {
  const result = await query('SELECT value FROM settings WHERE name = $1', [name]);
  return result.rows[0] ? result.rows[0].value : (DEFAULTS[name] ?? '');
}

export async function getSettings() {
  const out = { ...DEFAULTS };
  const result = await query('SELECT name, value FROM settings');
  for (const row of result.rows) {
    out[row.name] = row.value;
  }
  return out;
}

/** Only known keys can be written, so the table cannot grow arbitrary rows. */
export async function setSettings(updates) {
  for (const [name, value] of Object.entries(updates)) {
    if (!(name in DEFAULTS)) continue;
    await query(
      `INSERT INTO settings (name, value) VALUES ($1, $2)
       ON CONFLICT (name) DO UPDATE SET value = EXCLUDED.value`,
      [name, String(value)],
    );
  }
}

export async function trialHours() {
  const val = await getSetting('trial_hours');
  const n = Number.parseFloat(val);
  return Number.isFinite(n) && n > 0 ? n : 1;
}

export async function downloadFile() {
  const val = await getSetting('download_file');
  return val || DEFAULTS.download_file;
}
