'use client';

import { useState } from 'react';
import SettingsPanel from './SettingsPanel';

/**
 * Settings tab: a compact card for the store-wide options (download file,
 * store name / tagline). Trial length is edited in the Prices tab.
 */
export default function SettingsTab({ settings, onSave }) {
  const [saving, setSaving] = useState(false);
  const [status, setStatus] = useState(null);

  return (
    <div className="settings-tab">
      <div className="prices-head">
        <div>
          <h2 className="panel-title">Store Settings</h2>
          <p className="panel-copy">File download, nama toko, dan tagline yang tampil di landing page.</p>
        </div>
      </div>
      <SettingsPanel
        settings={settings}
        saving={saving}
        status={status}
        onDirty={() => setStatus(null)}
        onSave={async (payload) => {
          setSaving(true);
          setStatus(null);
          try {
            await onSave(payload);
            setStatus({ kind: 'ok', text: 'Tersimpan' });
          } catch (err) {
            setStatus({ kind: 'err', text: err.message || 'Gagal menyimpan settings' });
          } finally {
            setSaving(false);
          }
        }}
      />
    </div>
  );
}
