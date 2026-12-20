'use client';

/** Prev / Next pager with a "x–y of total" label. */
export default function Pager({ total, offset, limit, onPrev, onNext }) {
  const start = total === 0 ? 0 : offset + 1;
  const end = Math.min(offset + limit, total);

  return (
    <div className="pager" role="group" aria-label="Navigasi halaman">
      <span className="pager-label" aria-live="polite">
        {start}–{end} of {total}
      </span>
      <button
        type="button"
        className="btn-ghost btn-compact pager-btn"
        onClick={onPrev}
        disabled={offset <= 0}
        aria-label="Halaman sebelumnya"
        title="Halaman sebelumnya"
      >
        <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.2" aria-hidden="true">
          <path strokeLinecap="round" strokeLinejoin="round" d="M15 19l-7-7 7-7" />
        </svg>
      </button>
      <button
        type="button"
        className="btn-ghost btn-compact pager-btn"
        onClick={onNext}
        disabled={offset + limit >= total}
        aria-label="Halaman berikutnya"
        title="Halaman berikutnya"
      >
        <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.2" aria-hidden="true">
          <path strokeLinecap="round" strokeLinejoin="round" d="M9 5l7 7-7 7" />
        </svg>
      </button>
    </div>
  );
}
