'use client';

/** Prev / Next pager with a "x–y of total" label. */
export default function Pager({ total, offset, limit, onPrev, onNext }) {
  const start = total === 0 ? 0 : offset + 1;
  const end = Math.min(offset + limit, total);

  return (
    <div className="pager">
      <span className="pager-label">
        {start}–{end} of {total}
      </span>
      <button type="button" className="btn-ghost btn-compact" onClick={onPrev} disabled={offset <= 0}>
        ←
      </button>
      <button
        type="button"
        className="btn-ghost btn-compact"
        onClick={onNext}
        disabled={offset + limit >= total}
      >
        →
      </button>
    </div>
  );
}
