'use client';

import Link from 'next/link';

export default function AdminError({ error, retry }) {
  return (
    <div className="admin-root">
      <div className="store-ambient" aria-hidden="true">
        <div className="store-noise" />
        <div className="admin-spotlight" />
      </div>
      <div className="admin-shell">
        <div className="surface-card admin-loading admin-error-panel" role="alert">
          <span className="admin-error-title">Terjadi kesalahan pada panel admin</span>
          <span className="field-error">
            {error?.message || 'Halaman gagal dimuat. Coba muat ulang.'}
          </span>
          <div className="admin-error-actions">
            <button type="button" className="btn-accent btn-compact" onClick={() => retry()}>
              Coba lagi
            </button>
            <Link href="/admin" className="btn-ghost btn-compact">
              Muat ulang halaman
            </Link>
          </div>
        </div>
      </div>
    </div>
  );
}
