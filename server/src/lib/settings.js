import { query } from './db.js';

const DEFAULTS = {
  // How long a trial key lives, in hours. '0' disables the free trial.
  trial_hours: '1',
  // The Download button target: a file inside public/download/, or an
  // absolute https URL when the file is hosted off-site (too big to ship
  // with this deployment).
  download_file: 'noir.zip',
  // Storefront branding.
  store_name: 'noir',
  store_tagline: 'license store',
};

const LIMITS = {
  trialMinHours: 0.1,
  trialMaxHours: 720,
  downloadFileMax: 500,
  storeNameMax: 60,
  storeTaglineMax: 160,
};

// A plain file name inside public/download/ (no path separators / traversal).
const SAFE_FILENAME = /^[A-Za-z0-9][A-Za-z0-9._-]*$/;
const CONTROL_CHARS = /[\u0000-\u001f\u007f]/;

function isHttpsUrl(value) {
  if (!/^https:\/\//i.test(value) || /\s/.test(value)) return false;
  try {
    const url = new URL(value);
    return url.protocol === 'https:' && Boolean(url.hostname);
  } catch {
    return false;
  }
}

function cleanText(value) {
  return typeof value === 'string' ? value.trim().replace(/\s+/g, ' ') : '';
}

/**
 * Validates a settings PATCH body. Returns `{ ok: true, updates }` with the
 * normalized values to store, or `{ ok: false, errors }` (field -> message).
 * Unknown keys are ignored; every field present in the body is validated.
 */
export function validateSettingsPatch(body) {
  const errors = {};
  const updates = {};

  if ('trial_hours' in body) {
    const raw =
      typeof body.trial_hours === 'number'
        ? String(body.trial_hours)
        : typeof body.trial_hours === 'string'
          ? body.trial_hours.trim().replace(',', '.')
          : '';
    const hours = raw === '' ? NaN : Number(raw);
    const valid =
      Number.isFinite(hours) &&
      hours >= 0 &&
      hours <= LIMITS.trialMaxHours &&
      (hours === 0 || hours >= LIMITS.trialMinHours);
    if (!valid) {
      errors.trial_hours = `trial_hours harus 0 (nonaktif) atau antara ${LIMITS.trialMinHours}–${LIMITS.trialMaxHours} jam`;
    } else {
      updates.trial_hours = String(Number(hours.toFixed(3)));
    }
  }

  if ('download_file' in body) {
    const raw = typeof body.download_file === 'string' ? body.download_file.trim() : '';
    if (!raw) {
      errors.download_file = 'File download wajib diisi';
    } else if (raw.length > LIMITS.downloadFileMax) {
      errors.download_file = `File download maksimal ${LIMITS.downloadFileMax} karakter`;
    } else if (!SAFE_FILENAME.test(raw) && !isHttpsUrl(raw)) {
      errors.download_file =
        'File download harus berupa nama file polos (contoh: noir.zip) atau URL https:// yang valid';
    } else {
      updates.download_file = raw;
    }
  }

  if ('store_name' in body) {
    const raw = cleanText(body.store_name);
    if (!raw) {
      errors.store_name = 'Nama toko wajib diisi';
    } else if (raw.length > LIMITS.storeNameMax) {
      errors.store_name = `Nama toko maksimal ${LIMITS.storeNameMax} karakter`;
    } else if (CONTROL_CHARS.test(raw)) {
      errors.store_name = 'Nama toko mengandung karakter yang tidak didukung';
    } else {
      updates.store_name = raw;
    }
  }

  if ('store_tagline' in body) {
    const raw = cleanText(body.store_tagline);
    if (!raw) {
      errors.store_tagline = 'Tagline wajib diisi';
    } else if (raw.length > LIMITS.storeTaglineMax) {
      errors.store_tagline = `Tagline maksimal ${LIMITS.storeTaglineMax} karakter`;
    } else if (CONTROL_CHARS.test(raw)) {
      errors.store_tagline = 'Tagline mengandung karakter yang tidak didukung';
    } else {
      updates.store_tagline = raw;
    }
  }

  if (Object.keys(errors).length) return { ok: false, errors };
  return { ok: true, updates };
}

export async function getSetting(name) {
  const result = await query('SELECT value FROM settings WHERE name = $1', [name]);
  return result.rows[0] ? result.rows[0].value : (DEFAULTS[name] ?? '');
}

export async function getSettings() {
  const out = { ...DEFAULTS };
  const result = await query('SELECT name, value FROM settings');
  for (const row of result.rows) {
    if (row.name in DEFAULTS) out[row.name] = row.value;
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

/**
 * Configured trial length in hours. `0` means the free trial is disabled;
 * invalid / missing values fall back to the 1 hour default.
 */
export async function trialHours() {
  const val = await getSetting('trial_hours');
  const n = Number.parseFloat(val);
  return Number.isFinite(n) && n >= 0 ? n : 1;
}

export async function downloadFile() {
  const val = await getSetting('download_file');
  return val || DEFAULTS.download_file;
}
