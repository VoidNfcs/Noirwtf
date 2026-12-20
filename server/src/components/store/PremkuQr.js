import { rupiah } from '@/lib/format';

/** QRIS card for Premku deposits (base64 QR image + total with unique code). */
export default function PremkuQr({ order }) {
  const total = order.payment_total ?? order.amount_idr;
  return (
    <div className="premku-qr-card">
      <div className="premku-qr-head">
        <span>QRIS</span>
        <span className="premku-qr-badge">via Premku</span>
      </div>
      {order.qr_image ? (
        // eslint-disable-next-line @next/next/no-img-element
        <img className="premku-qr-img" src={order.qr_image} alt="QRIS pembayaran" />
      ) : (
        <div className="premku-qr-missing">QR belum tersedia</div>
      )}
      <div className="premku-qr-total">{rupiah(total)}</div>
      <div className="premku-qr-note">Bayar tepat sesuai nominal (termasuk kode unik).</div>
      {order.premku_invoice && (
        <div className="premku-qr-invoice mono">Invoice: {order.premku_invoice}</div>
      )}
    </div>
  );
}
