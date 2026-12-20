'use client';

/** Small "copy to clipboard" icon button used in tables. */
export default function CopyIconButton({ value, onCopy }) {
  async function copy() {
    try {
      await navigator.clipboard.writeText(value);
      onCopy(`Disalin: ${value}`);
    } catch {
      onCopy('Gagal menyalin — salin manual', 'err');
    }
  }

  return (
    <button type="button" className="copy-icon" onClick={copy} title="Copy" aria-label={`Copy ${value}`}>
      <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" aria-hidden="true">
        <rect x="9" y="9" width="13" height="13" rx="2" ry="2" />
        <path d="M5 15H4a2 2 0 01-2-2V4a2 2 0 012-2h9a2 2 0 012 2v1" />
      </svg>
    </button>
  );
}
