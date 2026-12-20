'use client';

import Link from 'next/link';
import { useSearchParams } from 'next/navigation';
import { Suspense, useCallback, useEffect, useState } from 'react';
import PremkuQr from '@/components/store/PremkuQr';
import { rupiah, planLabel, fmtDateTime, mmss } from '@/lib/format';

function QrisBox({ orderId }) {
  // Mock QRIS artwork: deterministic grid from the order id.
  // The Premku gateway returns a real QRIS image instead.
  const cells = [];
  let seed = 0;
  for (const ch of orderId) seed = (seed * 31 + ch.charCodeAt(0)) >>> 0;
  for (let i = 0; i < 81; i++) {
    seed = (seed * 1103515245 + 12345) >>> 0;
    cells.push((seed >>> 16) & 1);
  }
  return (
    <div className="qris-box" aria-label="QRIS mock">
      <div className="qris-grid">
        {cells.map((on, i) => (
          <span key={i} className={on ? 'qris-cell on' : 'qris-cell'} />
        ))}
      </div>
      <div className="qris-corners" />
      <span className="qris-badge">QRIS · MOCK</span>
    </div>
  );
}

async function fetchOrder(orderId) {
  let res;
  try {
    res = await fetch('/api/mock-pay?order_id=' + encodeURIComponent(orderId));
  } catch {
    throw new Error('Tidak bisa menghubungi server');
  }
  const body = await res.json().catch(() => ({}));
  if (!res.ok) throw new Error(body.message || `HTTP ${res.status}`);
  return body.data;
}

// A slow/out-of-order response must never downgrade a final state back to pending.
function mergeOrder(prev, next) {
  if (!next) return prev;
  if (prev?.status === 'paid' && next.status !== 'paid') return prev;
  if (prev && prev.status !== 'pending' && next.status === 'pending') return prev;
  return next;
}

function PayInner() {
  const params = useSearchParams();
  const orderId = params.get('order') || '';
  const [order, setOrder] = useState(null);
  const [error, setError] = useState(() => (orderId ? '' : 'Order tidak ditemukan di URL'));
  const [paying, setPaying] = useState(false);
  const [syncing, setSyncing] = useState(false);
  const [copied, setCopied] = useState(false);
  const [left, setLeft] = useState(0);

  const load = useCallback(async () => {
    try {
      const data = await fetchOrder(orderId);
      setOrder((prev) => mergeOrder(prev, data));
      setLeft(data.expires_in || 0);
    } catch (err) {
      setError(err.message || 'Tidak bisa menghubungi server');
    }
  }, [orderId]);

  useEffect(() => {
    if (!orderId) return;
    let cancelled = false;
    fetchOrder(orderId).then(
      (data) => {
        if (cancelled) return;
        setOrder(data);
        setLeft(data.expires_in || 0);
      },
      (err) => {
        if (!cancelled) setError(err.message || 'Tidak bisa menghubungi server');
      },
    );
    return () => {
      cancelled = true;
    };
  }, [orderId]);

  // Countdown for pending mock orders; at 0 refresh the server state.
  useEffect(() => {
    if (!order || order.status !== 'pending' || order.provider === 'premku') return;
    const t = setInterval(() => {
      setLeft((prev) => {
        if (prev <= 1) {
          clearInterval(t);
          load().catch(() => {});
          return 0;
        }
        return prev - 1;
      });
    }, 1000);
    return () => clearInterval(t);
  }, [order, load]);

  // Premku orders: poll gateway status every 5s until paid/expired/canceled.
  const provider = order?.provider || null;
  const phase = order?.status || null;
  useEffect(() => {
    if (!orderId || provider !== 'premku' || phase !== 'pending') return;
    let cancelled = false;
    let inFlight = false;
    async function tick() {
      // Background tabs do not need to poll; returning to the tab resumes.
      if (typeof document !== 'undefined' && document.hidden) return;
      if (inFlight) return;
      inFlight = true;
      try {
        const res = await fetch('/api/orders/sync', {
          method: 'POST',
          headers: { 'content-type': 'application/json' },
          body: JSON.stringify({ order_id: orderId }),
        });
        const body = await res.json().catch(() => ({}));
        if (!cancelled && res.ok && body.success) {
          setOrder((prev) => mergeOrder(prev, body.data));
          setError('');
        }
      } catch {
        // transient poll error; next tick retries
      } finally {
        inFlight = false;
      }
    }
    const kick = setTimeout(tick, 0);
    const t = setInterval(tick, 5000);
    return () => {
      cancelled = true;
      clearTimeout(kick);
      clearInterval(t);
    };
  }, [orderId, provider, phase]);

  async function syncNow() {
    setSyncing(true);
    setError('');
    try {
      const res = await fetch('/api/orders/sync', {
        method: 'POST',
        headers: { 'content-type': 'application/json' },
        body: JSON.stringify({ order_id: orderId }),
      });
      const body = await res.json().catch(() => ({}));
      if (!res.ok || !body.success) {
        setError(body.message || `HTTP ${res.status}`);
        return;
      }
      setOrder((prev) => mergeOrder(prev, body.data));
    } catch {
      setError('Tidak bisa menghubungi server');
    } finally {
      setSyncing(false);
    }
  }

  async function confirmPay() {
    setPaying(true);
    setError('');
    try {
      const res = await fetch('/api/mock-pay', {
        method: 'POST',
        headers: { 'content-type': 'application/json' },
        body: JSON.stringify({ order_id: orderId }),
      });
      const body = await res.json();
      if (!res.ok) {
        setError(body.message || `HTTP ${res.status}`);
        await load();
        return;
      }
      setOrder((prev) => mergeOrder(prev, body.data));
    } catch {
      setError('Tidak bisa menghubungi server');
    } finally {
      setPaying(false);
    }
  }

  async function copyKey() {
    try {
      await navigator.clipboard.writeText(order.key.key);
      setCopied(true);
    } catch {
      setCopied(false);
    }
  }

  if (error && !order) {
    return (
      <AppFrame>
        <main className="wrap pay-wrap">
          <div className="card pay-card">
            <h1 className="pay-title">Order tidak ditemukan</h1>
            <p className="hint">{error}</p>
            <Link className="btn-ghost" href="/">
              Kembali ke toko
            </Link>
          </div>
        </main>
      </AppFrame>
    );
  }

  if (!order) {
    return (
      <AppFrame>
        <main className="wrap pay-wrap">
          <p className="hint">Memuat order…</p>
        </main>
      </AppFrame>
    );
  }

  if (order.status === 'paid') {
    return (
      <AppFrame>
        <main className="wrap pay-wrap">
          <div className="card pay-card">
            <div className="paid-icon">✓</div>
            <h1 className="pay-title">Pembayaran berhasil</h1>
            <p className="hint">
              {order.plan?.name} · {rupiah(order.amount_idr)} · {planLabel(order.duration_days)}
            </p>

            <div className="key-box">
              <span className="key-label">Serial key kamu</span>
              <div className="key-value mono">{order.key?.key}</div>
              {order.key?.expires_at && (
                <span className="hint">Aktif sampai {fmtDateTime(order.key.expires_at)}</span>
              )}
            </div>

            <div className="pay-actions">
              <button type="button" className="primary" onClick={copyKey}>
                {copied ? 'Key disalin' : 'Copy key'}
              </button>
              <Link className="btn-ghost" href="/download">
                Download mod
              </Link>
            </div>
            <p className="hint">
              Simpan key ini. Masukkan key di aplikasi untuk aktivasi (1 key = 1 PC).
            </p>
          </div>
        </main>
      </AppFrame>
    );
  }

  const isPremku = order.provider === 'premku';
  const displayTotal = order.payment_total ?? order.amount_idr;

  return (
    <AppFrame>
      <main className="wrap pay-wrap">
        <div className="card pay-card">
          <div className="pay-head">
            <span className="hint">Order</span>
            <span className="mono">{order.order_id}</span>
          </div>

          <h1 className="pay-title">Scan QRIS untuk bayar</h1>
          <div className="pay-summary">
            <span>{order.plan?.name}</span>
            <strong>{rupiah(displayTotal)}</strong>
          </div>

          {order.status !== 'pending' ? (
            <div className="pay-state">
              <p className="trial-error">
                Order {order.status === 'expired' ? 'kedaluwarsa' : 'dibatalkan'}.
              </p>
              <Link className="btn-primary" href="/">
                Buat order baru
              </Link>
            </div>
          ) : isPremku ? (
            <>
              <PremkuQr order={order} />
              <div className="pay-countdown">Status pembayaran dicek otomatis.</div>
              <div className="pay-actions">
                <button type="button" className="primary" onClick={syncNow} disabled={syncing}>
                  {syncing ? 'Mengecek status…' : 'Cek status pembayaran'}
                </button>
                <Link className="btn-ghost" href="/">
                  Batal
                </Link>
              </div>
              <p className="hint">
                Bayar tepat sesuai nominal di atas (termasuk kode unik). Key lisensi terbit otomatis
                setelah pembayaran terkonfirmasi.
              </p>
            </>
          ) : (
            <>
              <QrisBox orderId={order.order_id} />
              <div className="pay-countdown">
                Selesaikan pembayaran dalam <strong>{mmss(left)}</strong>
              </div>
              <div className="pay-actions">
                <button type="button" className="primary" onClick={confirmPay} disabled={paying}>
                  {paying ? 'Memverifikasi...' : 'Saya sudah bayar'}
                </button>
                <Link className="btn-ghost" href="/">
                  Batal
                </Link>
              </div>
              <p className="hint">
                Mode demo: QRIS ini mock. Menekan “Saya sudah bayar” mensimulasikan callback
                gateway dan menerbitkan key secara otomatis.
              </p>
            </>
          )}

          {error && <div className="plan-error">{error}</div>}
        </div>
      </main>
    </AppFrame>
  );
}

/** Shared dark page frame: ambient layers + a small brand header. */
function AppFrame({ children }) {
  return (
    <div className="store-root app-shell">
      <div className="store-ambient" aria-hidden="true">
        <div className="store-noise" />
        <div className="store-spotlight" />
      </div>
      <header className="app-head">
        <Link className="store-brand" href="/">
          <span className="brand-mark">
            <span className="brand-mark-sheen" />
          </span>
          <span className="brand-text">
            <span className="store-name">noir</span>
            <span className="sub-title">license store</span>
          </span>
        </Link>
      </header>
      {children}
    </div>
  );
}

export default function PayPage() {
  return (
    <Suspense fallback={<main className="wrap pay-wrap"><p className="hint">Memuat…</p></main>}>
      <PayInner />
    </Suspense>
  );
}
