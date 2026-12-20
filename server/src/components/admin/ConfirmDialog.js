'use client';

import { useRef } from 'react';
import useDialog from './useDialog';

/**
 * Accessible confirmation dialog for destructive admin actions. Rendered
 * through the page's `confirm` state so it can sit above any open panel.
 */
export default function ConfirmDialog({ confirm, busy, error, onConfirm, onCancel }) {
  const cancelRef = useRef(null);
  const active = Boolean(confirm);
  const panelRef = useDialog({
    active,
    onClose: onCancel,
    busy,
    initialFocusRef: cancelRef,
  });

  if (!confirm) return null;

  const {
    kicker = 'Konfirmasi',
    title,
    message,
    detail,
    confirmLabel = 'Konfirmasi',
    cancelLabel = 'Batal',
    tone = 'danger',
  } = confirm;

  return (
    <div
      className="modal-backdrop active"
      onClick={(e) => {
        if (e.target === e.currentTarget && !busy) onCancel();
      }}
    >
      <div
        className="modal-panel surface-card confirm-dialog"
        role="alertdialog"
        aria-modal="true"
        aria-labelledby="confirm-title"
        aria-describedby={message ? 'confirm-message' : undefined}
        tabIndex={-1}
        ref={panelRef}
      >
        <div className="modal-head">
          <div>
            <div className="modal-kicker">{kicker}</div>
            <h3 className="modal-title" id="confirm-title">
              {title}
            </h3>
          </div>
          <button
            type="button"
            className="icon-btn"
            onClick={onCancel}
            disabled={busy}
            aria-label="Tutup"
          >
            <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
              <path strokeLinecap="round" strokeLinejoin="round" d="M6 18L18 6M6 6l12 12" />
            </svg>
          </button>
        </div>

        <div className="dialog-body">
          {message && (
            <p className="confirm-copy" id="confirm-message">
              {message}
            </p>
          )}
          {detail && <div className="confirm-detail mono">{detail}</div>}
          {error && (
            <div className="alert alert-danger" role="alert">
              {error}
            </div>
          )}
        </div>

        <div className="dialog-actions">
          <button
            type="button"
            className="btn-ghost"
            onClick={onCancel}
            disabled={busy}
            ref={cancelRef}
          >
            {cancelLabel}
          </button>
          <button
            type="button"
            className={tone === 'danger' ? 'btn-danger' : 'btn-accent'}
            onClick={onConfirm}
            disabled={busy}
          >
            {busy ? 'Memproses…' : confirmLabel}
          </button>
        </div>
      </div>
    </div>
  );
}
