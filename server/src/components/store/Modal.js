'use client';

import { useEffect, useRef } from 'react';

/** Icon button used by every modal header. */
function CloseButton({ onClick }) {
  return (
    <button type="button" className="icon-btn" onClick={onClick} aria-label="Tutup">
      <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
        <path strokeLinecap="round" strokeLinejoin="round" d="M6 18L18 6M6 6l12 12" />
      </svg>
    </button>
  );
}

/**
 * Animated dialog shell matching the store design: full-screen backdrop,
 * scale-in panel, closes on backdrop click and Escape.
 * `open` toggles the CSS state so exit animations still play.
 */
export function Modal({ open, onClose, kicker, title, children, maxWidth }) {
  const panel = useRef(null);

  useEffect(() => {
    if (!open) return;
    function onKey(e) {
      if (e.key === 'Escape') onClose();
    }
    document.addEventListener('keydown', onKey);
    const prev = document.body.style.overflow;
    document.body.style.overflow = 'hidden';
    panel.current?.focus();
    return () => {
      document.removeEventListener('keydown', onKey);
      document.body.style.overflow = prev;
    };
  }, [open, onClose]);

  return (
    <div
      className={`modal-backdrop${open ? ' active' : ''}`}
      aria-hidden={!open}
      onClick={(e) => {
        if (e.target === e.currentTarget) onClose();
      }}
    >
      <div
        className="modal-content"
        style={maxWidth ? { maxWidth } : undefined}
        role="dialog"
        aria-modal="true"
        aria-label={title}
        tabIndex={-1}
        ref={panel}
      >
        <div className="modal-head">
          <div>
            {kicker && <div className="modal-kicker">{kicker}</div>}
            <h3 className="modal-title">{title}</h3>
          </div>
          <CloseButton onClick={onClose} />
        </div>
        {children}
      </div>
    </div>
  );
}

/** Bottom-right toast; auto-hides after ~2.8s, errors use a red icon. */
export function Toast({ message, kind, visible }) {
  return (
    <div className={`toast${visible ? ' show' : ''}`} role="status" aria-live="polite">
      <span className={`toast-icon${kind === 'err' ? ' err' : ''}`}>
        {kind === 'err' ? (
          <svg width="12" height="12" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="3">
            <path strokeLinecap="round" d="M12 8v5M12 16.5v.5" />
          </svg>
        ) : (
          <svg width="12" height="12" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="3">
            <path strokeLinecap="round" strokeLinejoin="round" d="M5 13l4 4L19 7" />
          </svg>
        )}
      </span>
      <span>{message}</span>
    </div>
  );
}

/** Small button that copies a value; falls back to a hint when blocked. */
export function CopyButton({ value, onCopied }) {
  async function copy() {
    try {
      await navigator.clipboard.writeText(value);
      onCopied('Key berhasil disalin: ' + value);
    } catch {
      onCopied('Gagal menyalin — salin manual dari kolom key', 'err');
    }
  }
  return (
    <button type="button" className="btn-light copy-btn" onClick={copy}>
      Salin
    </button>
  );
}
