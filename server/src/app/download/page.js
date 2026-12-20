import Link from 'next/link';

export const metadata = {
  title: 'Download mod · noir',
};

// The download is a dialog on the landing page now, so this old URL points
// there instead of 404-ing for bookmarked links.
export const instant = false;

export default function DownloadPage() {
  return (
    <main className="wrap">
      <div className="card pay-card">
        <h1 className="pay-title">Download mod</h1>
        <p className="hint">
          Halaman download sekarang ada di beranda. Buka toko lalu klik tombol “Download”.
        </p>
        <Link className="btn-primary" href="/">
          Kembali ke toko
        </Link>
      </div>
    </main>
  );
}
