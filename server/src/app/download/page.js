import Link from 'next/link';
import { connection } from 'next/server';
import { trialHours } from '@/lib/settings';

export const metadata = {
  title: 'Download Mod Roblox',
  description:
    'Cara download noir mod menu untuk Roblox PC: siapkan serial key aktif, buka toko noir, klik Download, lalu masukkan key NOIR-XXXX-XXXX untuk mengunduh file mod terbaru.',
  alternates: {
    canonical: '/download',
  },
};

// The download is a dialog on the landing page now; this page stays as a
// crawlable entry point and redirect target for bookmarked links.
export const instant = false;

export default async function DownloadPage() {
  await connection();
  const trialEnabled = (await trialHours()) > 0;

  return (
    <main className="wrap">
      <div className="card pay-card">
        <h1 className="pay-title">Download mod noir menu untuk Roblox</h1>
        <p className="hint">
          File mod terbaru diunduh langsung dari beranda toko setelah serial key kamu
          diverifikasi. Satu key berlaku untuk satu PC dan bisa dipakai ulang selama masa
          aktifnya belum habis.
        </p>

        <ol className="download-steps">
          <li>
            Punya serial key aktif dari paket yang dibeli
            {trialEnabled ? ' atau trial gratis' : ''}.
          </li>
          <li>
            Buka beranda toko, lalu klik tombol <strong>Download</strong>.
          </li>
          <li>Masukkan serial key dengan format NOIR-XXXX-XXXX.</li>
          <li>Setelah key valid, unduh file mod terbaru yang tersedia.</li>
        </ol>

        <div className="cta-row">
          <Link className="btn-primary" href="/">
            Buka toko &amp; download
          </Link>
          <Link className="btn-outline" href="/#harga">
            Lihat harga
          </Link>
          <Link className="btn-outline" href="/#faq">
            FAQ
          </Link>
        </div>
      </div>
    </main>
  );
}
