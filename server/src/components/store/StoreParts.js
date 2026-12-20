'use client';

import { useStore } from './StoreProvider';
import { planLabel, rupiah } from '@/lib/format';

/* ── hero / trial buttons ──────────────────────────────────────────────────── */

export function HeroActions() {
  const { openDownload } = useStore();
  return (
    <div className="cta-row">
      <a href="#harga" className="btn-light">
        Lihat harga
        <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.2">
          <path strokeLinecap="round" strokeLinejoin="round" d="M19 9l-7 7-7-7" />
        </svg>
      </a>
      <button type="button" className="btn-outline" onClick={openDownload}>
        <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
          <path strokeLinecap="round" strokeLinejoin="round" d="M4 16v1a3 3 0 003 3h10a3 3 0 003-3v-1m-4-4l-4 4m0 0l-4-4m4 4V4" />
        </svg>
        Download mod
      </button>
    </div>
  );
}

export function TrialButton() {
  const { claimTrial } = useStore();
  return (
    <button type="button" className="btn-accent trial-btn" onClick={claimTrial}>
      Ambil trial
    </button>
  );
}

/* ── price list ────────────────────────────────────────────────────────────── */

const BENEFITS = [
  'Semua fitur mod menu & executor',
  '1 key = 1 PC (HWID lock)',
  'Update otomatis',
];

function Check() {
  return (
    <svg className="check" width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.5">
      <path strokeLinecap="round" strokeLinejoin="round" d="M5 13l4 4L19 7" />
    </svg>
  );
}

function ClockIcon() {
  return (
    <svg width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
      <path strokeLinecap="round" strokeLinejoin="round" d="M12 8v4l3 3m6-3a9 9 0 11-18 0 9 9 0 0118 0z" />
    </svg>
  );
}

/** Price list. The middle plan is highlighted as "best value". */
export default function PlanGrid({ plans }) {
  const { buy } = useStore();
  const featuredId = plans.length === 3 ? plans[1].id : null;

  return (
    <div className="pricing-grid">
      {plans.map((plan) => {
        const featured = plan.id === featuredId;
        return (
          <div key={plan.id} className={`plan-card bento-card${featured ? ' featured' : ''}`}>
            {featured && <span className="plan-badge">Best value</span>}
            <div className="plan-body">
              <div className="plan-top">
                <span className="plan-name">{plan.name}</span>
                <span className={`plan-code${featured ? ' violet' : ''}`}>code: {plan.code}</span>
              </div>
              <div>
                <div className="plan-price">{rupiah(plan.price_idr)}</div>
                <div className={`plan-duration${featured ? ' violet' : ''}`}>
                  <ClockIcon />
                  aktif {planLabel(plan)}
                </div>
              </div>
              <ul className="plan-list">
                {BENEFITS.map((b) => (
                  <li key={b}>
                    <Check />
                    <span>{b}</span>
                  </li>
                ))}
              </ul>
            </div>
            <button
              type="button"
              className={featured ? 'btn-light w-full' : 'btn-outline w-full'}
              onClick={() => buy(plan)}
            >
              Beli Sekarang
            </button>
          </div>
        );
      })}
    </div>
  );
}

/* ── download banner ───────────────────────────────────────────────────────── */

/** Key field + submit that opens the download dialog and checks the key. */
export function BannerDownload() {
  const { checkKey } = useStore();
  return (
    <form
      className="banner-form"
      onSubmit={(e) => {
        e.preventDefault();
        const input = e.currentTarget.elements.namedItem('banner-key');
        checkKey(input?.value || '');
      }}
    >
      <input
        name="banner-key"
        type="text"
        placeholder="NOIR-XXXX-XXXX"
        className="key-input"
        autoComplete="off"
      />
      <button type="submit" className="btn-light">
        <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.2">
          <path strokeLinecap="round" strokeLinejoin="round" d="M4 16v1a3 3 0 003 3h10a3 3 0 003-3v-1m-4-4l-4 4m0 0l-4-4m4 4V4" />
        </svg>
        Download mod
      </button>
    </form>
  );
}
