'use client';

import { useCallback, useEffect, useRef, useState } from 'react';
import { useStore } from './StoreProvider';

function MenuIcon({ children }) {
  return (
    <span className="mobile-menu-icon" aria-hidden="true">
      <svg
        width="16"
        height="16"
        viewBox="0 0 24 24"
        fill="none"
        stroke="currentColor"
        strokeWidth="2"
        strokeLinecap="round"
        strokeLinejoin="round"
      >
        {children}
      </svg>
    </span>
  );
}

function MenuArrow() {
  return (
    <svg
      className="mobile-menu-arrow"
      width="16"
      height="16"
      viewBox="0 0 24 24"
      fill="none"
      stroke="currentColor"
      strokeWidth="2"
      strokeLinecap="round"
      strokeLinejoin="round"
      aria-hidden="true"
    >
      <path d="m9 18 6-6-6-6" />
    </svg>
  );
}

/** Header navigation. Client component because the buttons open dialogs. */
export default function StoreHeader({ storeName, tagline, trialEnabled = true }) {
  const { openDownload, claimTrial, openAdmin } = useStore();
  const [menuOpen, setMenuOpen] = useState(false);
  const burgerRef = useRef(null);
  const menuRef = useRef(null);

  const closeMenu = useCallback(() => setMenuOpen(false), []);

  useEffect(() => {
    if (!menuOpen) return;

    function onKeyDown(e) {
      if (e.key === 'Escape') {
        e.preventDefault();
        setMenuOpen(false);
        burgerRef.current?.focus();
        return;
      }
      if (e.key !== 'Tab') return;
      const menu = menuRef.current;
      const focusables = [
        burgerRef.current,
        ...(menu ? menu.querySelectorAll('a[href], button:not(:disabled)') : []),
      ].filter(Boolean);
      if (!focusables.length) return;
      const first = focusables[0];
      const last = focusables[focusables.length - 1];
      if (e.shiftKey && document.activeElement === first) {
        e.preventDefault();
        last.focus();
      } else if (!e.shiftKey && document.activeElement === last) {
        e.preventDefault();
        first.focus();
      }
    }

    const desktop = window.matchMedia('(min-width: 768px)');
    function onBreakpoint(e) {
      if (e.matches) setMenuOpen(false);
    }

    document.addEventListener('keydown', onKeyDown);
    desktop.addEventListener('change', onBreakpoint);
    return () => {
      document.removeEventListener('keydown', onKeyDown);
      desktop.removeEventListener('change', onBreakpoint);
    };
  }, [menuOpen]);

  function runFromMenu(action) {
    setMenuOpen(false);
    action();
  }

  return (
    <>
      <div
        className={`mobile-menu-backdrop${menuOpen ? ' open' : ''}`}
        aria-hidden="true"
        onClick={closeMenu}
      />
      <header className="store-header">
        <div className="store-header-inner">
          <a href="#top" className="brand" onClick={closeMenu}>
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

          <nav className="store-nav" aria-label="Navigasi utama">
            <a href="#harga" className="nav-link">
              Harga
            </a>
            {trialEnabled && (
              <button type="button" className="nav-link" onClick={claimTrial}>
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

          <button
            type="button"
            ref={burgerRef}
            className="nav-burger"
            aria-label={menuOpen ? 'Tutup menu' : 'Buka menu'}
            aria-expanded={menuOpen}
            aria-controls="store-mobile-menu"
            onClick={() => setMenuOpen((open) => !open)}
          >
            <span className="nav-burger-lines" aria-hidden="true">
              <span />
              <span />
              <span />
            </span>
          </button>
        </div>
      </header>

      <nav
        id="store-mobile-menu"
        ref={menuRef}
        className={`mobile-menu${menuOpen ? ' open' : ''}`}
        aria-label="Menu navigasi"
        aria-hidden={!menuOpen}
      >
        <div className="mobile-menu-inner">
          <a href="#harga" className="mobile-menu-link" onClick={closeMenu}>
            <MenuIcon>
              <path d="M20.6 13.4 13.4 20.6a2 2 0 0 1-2.8 0L2 12V2h10l8.6 8.6a2 2 0 0 1 0 2.8Z" />
              <circle cx="7" cy="7" r="1.5" />
            </MenuIcon>
            <span className="mobile-menu-label">Harga</span>
            <MenuArrow />
          </a>

          {trialEnabled && (
            <button
              type="button"
              className="mobile-menu-link"
              onClick={() => runFromMenu(claimTrial)}
            >
              <MenuIcon>
                <circle cx="12" cy="12" r="9" />
                <path d="M12 7v5l3 2" />
              </MenuIcon>
              <span className="mobile-menu-label">Trial</span>
              <MenuArrow />
            </button>
          )}

          <button
            type="button"
            className="mobile-menu-link"
            onClick={() => runFromMenu(openDownload)}
          >
            <MenuIcon>
              <path d="M12 3v12" />
              <path d="m7 10 5 5 5-5" />
              <path d="M5 21h14" />
            </MenuIcon>
            <span className="mobile-menu-label">Download</span>
            <MenuArrow />
          </button>

          <button
            type="button"
            className="mobile-menu-link"
            onClick={() => runFromMenu(openAdmin)}
          >
            <MenuIcon>
              <rect x="4" y="11" width="16" height="10" rx="2" />
              <path d="M8 11V7a4 4 0 0 1 8 0v4" />
            </MenuIcon>
            <span className="mobile-menu-label">Admin</span>
            <MenuArrow />
          </button>
        </div>
      </nav>
    </>
  );
}
