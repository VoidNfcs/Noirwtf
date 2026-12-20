import StoreHeader from '@/components/store/StoreHeader';
import PlanGrid, { BannerDownload, HeroActions, TrialButton } from '@/components/store/StoreParts';
import StoreProvider from '@/components/store/StoreProvider';
import { listActivePlans } from '@/lib/plans';
import { getSetting, trialHours } from '@/lib/settings';
import { connection } from 'next/server';

// Landing page: prices and settings are read per request from PostgreSQL, so the
// route renders on demand (async DB reads are naturally per-request).
export const instant = false;

const FEATURES = [
  {
    span: 'wide',
    tone: 'violet',
    kicker: 'Combat',
    title: 'Aimbot halus dengan smoothing & prediksi',
    body: 'Humanized aim curve dengan FOV dinamis dan kalkulasi pergerakan target.',
    icon: (
      <>
        <circle cx="12" cy="12" r="9" />
        <circle cx="12" cy="12" r="3" />
        <path d="M12 3v3m0 12v3M3 12h3m12 0h3" />
      </>
    ),
  },
  {
    span: 'wide',
    tone: 'cyan',
    kicker: 'Perception',
    title: 'Visuals ESP: box, nama, jarak, skeleton',
    body: 'Rendering overlay ringan 144Hz+ tanpa penurunan FPS di map ramai.',
    icon: (
      <>
        <path d="M2 12s3.5-7 10-7 10 7 10 7-3.5 7-10 7-10-7-10-7Z" />
        <circle cx="12" cy="12" r="3" />
      </>
    ),
  },
  {
    span: 'narrow',
    tone: 'amber',
    kicker: 'Movement',
    title: 'Misc: fly, speed, noclip, infinite jump',
    icon: <path strokeLinecap="round" strokeLinejoin="round" d="M13 10V3L4 14h7v7l9-11h-7z" />,
  },
  {
    span: 'narrow',
    tone: 'emerald',
    kicker: 'Scripting',
    title: 'Level 7 executor bawaan',
    icon: (
      <>
        <polyline points="4 17 10 11 4 5" />
        <line x1="12" y1="19" x2="20" y2="19" />
      </>
    ),
  },
  {
    span: 'narrow',
    tone: 'indigo',
    kicker: 'Reliability',
    title: 'Update otomatis — tetap jalan setelah Roblox update',
    icon: (
      <path
        strokeLinecap="round"
        strokeLinejoin="round"
        d="M4 4v5h.582m15.356 2A8.001 8.001 0 004.582 9m0 0H9m11 11v-5h-.581m0 0a8.003 8.003 0 01-15.357-2m15.357 2H15"
      />
    ),
  },
];

export default async function Home() {
  await connection(); // async DB read: render per request, never prerender
  const plans = await listActivePlans();
  const hours = await trialHours();
  const storeName = (await getSetting('store_name')) || 'noir';
  const tagline = (await getSetting('store_tagline')) || 'license store';

  return (
    <div id="top" className="store-root">
      <div className="store-ambient" aria-hidden="true">
        <div className="store-noise" />
        <div className="store-spotlight" />
      </div>

      <StoreProvider trialHours={hours}>
        <StoreHeader storeName={storeName} tagline={tagline} />

        <main className="store-main">
          {/* Hero */}
          <section className="hero">
            <span className="hero-pill">
              <span className="hero-dot" />
              lisensi resmi · 1 key = 1 PC
            </span>
            <h1>
              {storeName} <span className="hero-accent">mod menu</span>
            </h1>
            <p className="hero-copy">
              Akses penuh ke mod menu, dibayar per hari, minggu, atau bulan. Bayar QRIS,
              key langsung terbit otomatis.
            </p>
            <HeroActions />
          </section>

          {/* Bento features */}
          <section className="bento-grid" aria-label="Fitur utama">
            {FEATURES.map((f) => (
              <div key={f.kicker} className={`bento-card feature feature-${f.span}`}>
                <span className={`feature-icon ${f.span === 'narrow' ? 'sm' : ''} tone-${f.tone}`}>
                  <svg
                    width={f.span === 'narrow' ? 16 : 20}
                    height={f.span === 'narrow' ? 16 : 20}
                    viewBox="0 0 24 24"
                    fill="none"
                    stroke="currentColor"
                    strokeWidth="1.8"
                  >
                    {f.icon}
                  </svg>
                </span>
                <div>
                  <div className={`feature-kicker tone-${f.tone}`}>{f.kicker}</div>
                  <h3 className={f.span === 'narrow' ? 'feature-title sm' : 'feature-title'}>
                    {f.title}
                  </h3>
                  {f.body && <p className="feature-body">{f.body}</p>}
                </div>
              </div>
            ))}
          </section>

          {/* Free trial */}
          <section aria-label="Trial gratis">
            <div className="trial-banner">
              <span className="trial-glow" aria-hidden="true" />
              <div className="trial-left">
                <span className="feature-icon trial-icon">
                  <svg
                    width="20"
                    height="20"
                    viewBox="0 0 24 24"
                    fill="none"
                    stroke="currentColor"
                    strokeWidth="1.8"
                  >
                    <circle cx="12" cy="12" r="10" />
                    <polyline points="12 6 12 12 16 14" />
                  </svg>
                </span>
                <div>
                  <div className="trial-title-row">
                    <h2>Coba gratis {hours} jam</h2>
                    <span className="trial-badge">Free trial</span>
                  </div>
                  <p className="trial-copy">1x per jaringan. Tanpa kartu, tanpa registrasi.</p>
                </div>
              </div>
              <TrialButton />
            </div>
          </section>

          {/* Pricing */}
          <section id="harga" className="pricing">
            <div className="section-head">
              <div>
                <h2>Price list</h2>
                <p className="section-sub">Harga per akun. Berlaku sampai masa aktif habis.</p>
              </div>
              <div className="section-tag">
                <span className="hero-dot" />
                Pembayaran QRIS
              </div>
            </div>
            <PlanGrid plans={plans} />
          </section>

          {/* Download banner */}
          <section aria-label="Download mod">
            <div className="download-banner bento-card">
              <div>
                <h2>Sudah punya key?</h2>
                <p className="section-sub">Masukkan key untuk mengunduh file mod terbaru.</p>
              </div>
              <BannerDownload />
            </div>
          </section>
        </main>

        <footer className="store-footer">
          <div className="store-footer-inner">
            <span>
              © {new Date().getFullYear()} {storeName}
            </span>
            <span className="mono">Admin endpoints are protected</span>
          </div>
        </footer>
      </StoreProvider>
    </div>
  );
}
