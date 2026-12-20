'use client';

import { useState } from 'react';

/** Store settings: download file and branding. */
export default function SettingsPanel({ settings, onSave, saving }) {
  const [form, setForm] = useState(settings);
  const [saved, setSaved] = useState(false);

  function set(name, value) {
    setForm((f) => ({ ...f, [name]: value }));
    setSaved(false);
  }

  async function submit(e) {
    e.preventDefault();
    await onSave({
      download_file: form.download_file,
      store_name: form.store_name,
      store_tagline: form.store_tagline,
    });
    setSaved(true);
  }

  return (
    <form className="surface-card settings-grid" onSubmit={submit}>
      <div className="field">
        <label htmlFor="s-file" className="field-label">
          File download (nama file di public/download/ atau URL https://…)
        </label>
        <input
          id="s-file"
          type="text"
          className="admin-input mono"
          value={form.download_file}
          onChange={(e) => set('download_file', e.target.value)}
        />
      </div>
      <div className="field">
        <label htmlFor="s-name" className="field-label">
          Nama toko
        </label>
        <input
          id="s-name"
          type="text"
          className="admin-input"
          value={form.store_name}
          onChange={(e) => set('store_name', e.target.value)}
        />
      </div>
      <div className="field settings-wide">
        <label htmlFor="s-tagline" className="field-label">
          Tagline
        </label>
        <input
          id="s-tagline"
          type="text"
          className="admin-input"
          value={form.store_tagline}
          onChange={(e) => set('store_tagline', e.target.value)}
        />
      </div>
      <div className="settings-actions">
        <button type="submit" className="btn-accent" disabled={saving}>
          {saving ? 'Menyimpan…' : 'Simpan'}
        </button>
        {saved && <span className="inline-status ok">Tersimpan</span>}
      </div>
    </form>
  );
}
