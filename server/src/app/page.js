import Link from 'next/link';
import StoreHeader from '@/components/store/StoreHeader';
import PlanGrid, { BannerDownload, HeroActions, TrialButton } from '@/components/store/StoreParts';
import StoreProvider from '@/components/store/StoreProvider';
import { planLabel } from '@/lib/format';
import { listActivePlans } from '@/lib/plans';
import {
  SITE_DESCRIPTION,
  SITE_NAME,
  SITE_URL,
} from '@/lib/seo';
import { getSetting, trialHours } from '@/lib/settings';
import { connection } from 'next/server';

// Landing page: prices and settings are read per request from PostgreSQL, so the
// route renders on demand (async DB reads are naturally per-request).
export const instant = false;

export const metadata = {
  alternates: {
    canonical: '/',
  },
};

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

function buildFaqs(storeName, trialEnabled, hours) {
  const faqs = [
    {
      q: `Apa itu ${storeName} mod menu?`,
      a: `${storeName} adalah mod menu Roblox untuk PC Windows dengan fitur visual (ESP, chams, lighting), combat (aimbot, silent aim, triggerbot), movement, serta utility seperti explorer, config, dan keybind.`,
    },
    {
      q: `Berapa harga lisensi ${storeName}?`,
      a: 'Harga mengikuti paket aktif di halaman toko, mulai dari paket harian, mingguan, hingga bulanan. Semua pembayaran dilakukan lewat QRIS dan serial key terbit otomatis setelah pembayaran terkonfirmasi.',
    },
  ];
  if (trialEnabled) {
    faqs.push({
      q: 'Apakah ada trial gratis?',
      a: `Ada. Trial gratis bisa diklaim 1x per jaringan dengan durasi ${hours} jam, tanpa kartu dan tanpa registrasi.`,
    });
  }
  faqs.push(
    {
      q: 'Bagaimana cara membeli dan membayar?',
      a: 'Pilih paket lalu klik Beli Sekarang. Halaman pembayaran akan menampilkan QRIS beserta nominal yang harus dibayar. Status pembayaran dicek otomatis dan key langsung muncul setelah terkonfirmasi.',
    },
    {
      q: 'Apakah satu key bisa dipakai di banyak PC?',
      a: 'Tidak. Satu serial key berlaku untuk 1 PC dan terikat ke HWID perangkat. Jika kamu mengganti perangkat atau perlu reset HWID, hubungi admin toko.',
    },
    {
      q: 'Apakah mod menu tetap jalan setelah Roblox update?',
      a: `Ya. Saat startup, client ${storeName} mengecek dan mengunduh offsets terbaru secara otomatis. Jika pengecekan gagal, cache offsets terakhir yang valid tetap dipakai.`,
    },
    {
      q: 'Bagaimana cara download file mod?',
      a: 'Setelah memiliki key aktif, buka beranda toko lalu klik tombol Download dan masukkan serial key format NOIR-XXXX-XXXX. Sistem memverifikasi key sebelum mengarahkan ke file mod terbaru.',
    },
    {
      q: 'Metode pembayaran apa yang didukung?',
      a: 'Pembayaran saat ini diproses melalui QRIS oleh payment gateway Premku. Kamu bisa membayar dari aplikasi bank atau e-wallet yang mendukung QRIS.',
    },
  );
  return faqs;
}

export default async function Home() {
  await connection(); // async DB read: render per request, never prerender
  const plans = await listActivePlans();
  const hours = await trialHours();
  const trialEnabled = hours > 0;
  const storeName = (await getSetting('store_name')) || 'noir';
  const tagline = (await getSetting('store_tagline')) || 'license store';
  const faqs = buildFaqs(storeName, trialEnabled, hours);
  const brandDescription = `${storeName} adalah mod menu Roblox PC dengan ESP, aimbot, movement, dan update otomatis. Bayar QRIS, key langsung terbit otomatis.${
    trialEnabled ? ' Tersedia trial gratis.' : ''
  }`;

  const jsonLd = {
    '@context': 'https://schema.org',
    '@graph': [
      {
        '@type': 'WebSite',
        '@id': `${SITE_URL}/#website`,
        url: `${SITE_URL}/`,
        name: SITE_NAME,
        description: SITE_DESCRIPTION,
        inLanguage: 'id-ID',
        publisher: { '@id': `${SITE_URL}/#organization` },
      },
      {
        '@type': 'Organization',
        '@id': `${SITE_URL}/#organization`,
        name: SITE_NAME,
        url: `${SITE_URL}/`,
        logo: `${SITE_URL}/favicon.ico`,
      },
      {
        '@type': 'SoftwareApplication',
        '@id': `${SITE_URL}/#app`,
        name: `${storeName} mod menu`,
        applicationCategory: 'GameApplication',
        operatingSystem: 'Windows 10, Windows 11',
        description: brandDescription,
        url: `${SITE_URL}/`,
        image: `${SITE_URL}/opengraph-image`,
        offers: plans.map((plan) => ({
          '@type': 'Offer',
          name: `${plan.name} (${planLabel(plan)})`,
          price: Number(plan.price_idr),
          priceCurrency: 'IDR',
          availability: 'https://schema.org/InStock',
          url: `${SITE_URL}/#harga`,
        })),
        publisher: { '@id': `${SITE_URL}/#organization` },
      },
      {
        '@type': 'FAQPage',
        '@id': `${SITE_URL}/#faq`,
        mainEntity: faqs.map((item) => ({
          '@type': 'Question',
          name: item.q,
          acceptedAnswer: {
            '@type': 'Answer',
            text: item.a,
          },
        })),
      },
    ],
  };

  return (
    <div id="top" className="store-root">
      <script
        type="application/ld+json"
        dangerouslySetInnerHTML={{
          __html: JSON.stringify(jsonLd).replace(/</g, '\\u003c'),
        }}
      />
      <div className="store-ambient" aria-hidden="true">
        <div className="store-noise" />
        <div className="store-spotlight" />
      </div>

      <StoreProvider trialHours={hours}>
        <StoreHeader storeName={storeName} tagline={tagline} trialEnabled={trialEnabled} />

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
          <section id="fitur" aria-labelledby="fitur-title">
            <div className="section-head">
              <div>
                <h2 id="fitur-title">Fitur {storeName} mod menu</h2>
                <p className="section-sub">
                  Overlay Roblox PC dengan ESP, aimbot, movement, lighting, dan update otomatis.
                </p>
              </div>
              <div className="section-tag">
                <span className="hero-dot" />
                Update otomatis
              </div>
            </div>
            <div className="bento-grid">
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
            </div>
          </section>

          {/* Free trial */}
          {trialEnabled && (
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
          )}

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

          {/* FAQ */}
          <section id="faq" className="faq" aria-labelledby="faq-title">
            <div className="section-head">
              <div>
                <h2 id="faq-title">Pertanyaan yang sering diajukan</h2>
                <p className="section-sub">
                  Info lisensi, pembayaran QRIS{trialEnabled ? ', trial gratis,' : ''} dan download
                  mod {storeName}.
                </p>
              </div>
            </div>
            <div className="faq-grid">
              {faqs.map((item) => (
                <article key={item.q} className="bento-card faq-item">
                  <h3>{item.q}</h3>
                  <p>{item.a}</p>
                </article>
              ))}
            </div>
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
              © {new Date().getFullYear()} {storeName} · mod menu Roblox
            </span>
            <nav className="store-footer-nav" aria-label="Navigasi footer">
              <a href="#fitur">Fitur</a>
              <a href="#harga">Harga</a>
              <a href="#faq">FAQ</a>
              <Link href="/download">Download</Link>
            </nav>
            <span className="mono">noir.wtf</span>
          </div>
        </footer>
      </StoreProvider>
    </div>
  );
}
