'use client';

import { useState } from 'react';

const SAFE_FILENAME = /^[A-Za-z0-9][A-Za-z0-9._-]*$/;

function isHttpsUrl(value) {
  if (!/^https:\/\//i.test(value) || /\s/.test(value)) return false;
  try {
    const url = new URL(value);
    return url.protocol === 'https:' && Boolean(url.hostname);
  } catch {
    return false;
  }
}

function validate(form) {
  const errors = {};
  const file = form.download_file.trim();
  if (!file) errors.download_file = 'File download wajib diisi';
  else if (file.length > 500) errors.download_file = 'File download maksimal 500 karakter';
  else if (!SAFE_FILENAME.test(file) && !isHttpsUrl(file)) {
    errors.download_file =
      'Gunakan nama file polos (contoh: noir.zip) atau URL https:// yang valid';
  }

  const name = form.store_name.trim().replace(/\s+/g, ' ');
  if (!name) errors.store_name = 'Nama toko wajib diisi';
  else if (name.length > 60) errors.store_name = 'Nama toko maksimal 60 karakter';

  const tagline = form.store_tagline.trim().replace(/\s+/g, ' ');
  if (!tagline) errors.store_tagline = 'Tagline wajib diisi';
  else if (tagline.length > 160) errors.store_tagline = 'Tagline maksimal 160 karakter';

  return errors;
}

/** Store settings: download file and branding. */
export default function SettingsPanel({ settings, onSave, saving, status, onDirty }) {
  const baseKey = [settings.download_file, settings.store_name, settings.store_tagline].join('\u0000');
  const [draft, setDraft] = useState(null);
  const [errors, setErrors] = useState({});
  const form = draft && draft.baseKey === baseKey ? draft.form : settings;

  function set(name, value) {
    setDraft({ baseKey, form: { ...form, [name]: value } });
    setErrors((e) => {
      if (!e[name]) return e;
      const copy = { ...e };
      delete copy[name];
      return copy;
    });
    onDirty?.();
  }

  async function submit(e) {
    e.preventDefault();
    if (saving) return;
    const errs = validate(form);
    setErrors(errs);
    if (Object.keys(errs).length) return;
    await onSave({
      download_file: form.download_file.trim(),
      store_name: form.store_name.trim().replace(/\s+/g, ' '),
      store_tagline: form.store_tagline.trim().replace(/\s+/g, ' '),
    });
  }

  return (
    <form className="surface-card settings-grid" onSubmit={submit} noValidate>
      <div className="field">
        <label htmlFor="s-file" className="field-label">
          File download
        </label>
        <input
          id="s-file"
          type="text"
          autoComplete="off"
          spellCheck={false}
          maxLength={500}
          className="admin-input mono"
          placeholder="noir.zip atau https://…"
          value={form.download_file}
          disabled={saving}
          aria-invalid={Boolean(errors.download_file) || undefined}
          aria-describedby={errors.download_file ? 's-file-error' : 's-file-hint'}
          onChange={(e) => set('download_file', e.target.value)}
        />
        {errors.download_file ? (
          <p className="field-error" id="s-file-error" role="alert">
            {errors.download_file}
          </p>
        ) : (
          <p className="field-hint" id="s-file-hint">
            Nama file di folder public/download/ atau URL https://
          </p>
        )}
      </div>

      <div className="field">
        <label htmlFor="s-name" className="field-label">
          Nama toko
        </label>
        <input
          id="s-name"
          type="text"
          autoComplete="off"
          maxLength={60}
          className="admin-input"
          value={form.store_name}
          disabled={saving}
          aria-invalid={Boolean(errors.store_name) || undefined}
          aria-describedby={errors.store_name ? 's-name-error' : undefined}
          onChange={(e) => set('store_name', e.target.value)}
        />
        {errors.store_name && (
          <p className="field-error" id="s-name-error" role="alert">
            {errors.store_name}
          </p>
        )}
      </div>

      <div className="field settings-wide">
        <label htmlFor="s-tagline" className="field-label">
          Tagline
        </label>
        <input
          id="s-tagline"
          type="text"
          autoComplete="off"
          maxLength={160}
          className="admin-input"
          value={form.store_tagline}
          disabled={saving}
          aria-invalid={Boolean(errors.store_tagline) || undefined}
          aria-describedby={errors.store_tagline ? 's-tagline-error' : undefined}
          onChange={(e) => set('store_tagline', e.target.value)}
        />
        {errors.store_tagline && (
          <p className="field-error" id="s-tagline-error" role="alert">
            {errors.store_tagline}
          </p>
        )}
      </div>

      <div className="settings-actions">
        <button type="submit" className="btn-accent" disabled={saving}>
          {saving ? 'Menyimpan…' : 'Simpan'}
        </button>
        {status && (
          <span className={`inline-status ${status.kind}`} role="status" aria-live="polite">
            {status.text}
          </span>
        )}
      </div>
    </form>
  );
}
