'use client';

import { useState } from 'react';
import SettingsPanel from './SettingsPanel';

/**
 * Settings tab: a compact card for the store-wide options that the mockup
 * groups under "config" (download file, store name / tagline). Trial length
 * is edited in the Prices tab.
 */
export default function SettingsTab({ settings, onSave }) {
  const [saving, setSaving] = useState(false);

  if (!settings) return <p className="panel-copy">Memuat settings…</p>;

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
        onSave={async (payload) => {
          setSaving(true);
          try {
            await onSave(payload);
          } finally {
            setSaving(false);
          }
        }}
      />
    </div>
  );
}
