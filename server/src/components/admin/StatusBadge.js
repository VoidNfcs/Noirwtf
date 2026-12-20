'use client';

const TONES = {
  ACTIVE: 'emerald',
  TRIAL: 'violet',
  EXPIRED: 'zinc',
  REVOKED: 'rose',
  PAID: 'emerald',
  PENDING: 'amber',
  CANCELED: 'zinc',
};

const LABELS = {
  ACTIVE: 'Active',
  TRIAL: 'Trial',
  EXPIRED: 'Expired',
  REVOKED: 'Revoked',
  PAID: 'PAID',
  PENDING: 'PENDING',
  CANCELED: 'CANCELED',
};

/** Pill badge with the mockup palette (emerald / violet / zinc / rose / amber). */
export default function StatusBadge({ state }) {
  const tone = TONES[state] || 'zinc';
  return (
    <span className={`status-pill tone-${tone}`}>
      {tone !== 'zinc' && <span className="status-dot" />}
      {LABELS[state] || state}
    </span>
  );
}
