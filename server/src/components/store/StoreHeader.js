'use client';

import { useStore } from './StoreProvider';

/** Header navigation. Client component because the buttons open dialogs. */
export default function StoreHeader({ storeName, tagline, trialEnabled = true }) {
  const { openDownload, claimTrial, openAdmin } = useStore();

  return (
    <header className="store-header">
      <div className="store-header-inner">
        <a href="#top" className="brand">
          <span className="brand-mark">
            <span className="brand-mark-sheen" />
            <svg
              width="16"
              height="16"
              viewBox="0 0 24 24"
              fill="none"
              stroke="currentColor"
              strokeWidth="2.4"
              strokeLinecap="round"
              strokeLinejoin="round"
            >
              <path d="M5 19V5l14 14V5" />
            </svg>
          </span>
          <span className="brand-text">
            <span className="brand-name">
              {storeName}
              <span className="brand-dot" title="Server online" />
            </span>
            <span className="brand-sub">{tagline}</span>
          </span>
        </a>

        <nav className="store-nav">
          <a href="#harga" className="nav-link hide-sm">
            Harga
          </a>
          {trialEnabled && (
            <button type="button" className="nav-link hide-sm" onClick={claimTrial}>
              Trial
            </button>
          )}
          <button type="button" className="nav-link" onClick={openDownload}>
            Download
          </button>
          <button type="button" className="nav-link" onClick={openAdmin}>
            <span>Admin</span>
            <svg width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
              <rect x="3" y="11" width="18" height="11" rx="2" ry="2" />
              <path d="M7 11V7a5 5 0 0 1 10 0v4" />
            </svg>
          </button>
        </nav>
      </div>
    </header>
  );
}
