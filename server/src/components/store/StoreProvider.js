'use client';

import Link from 'next/link';
import { useRouter } from 'next/navigation';
import { createContext, useCallback, useContext, useEffect, useRef, useState } from 'react';
import AdminRedirectModal from './AdminRedirectModal';
import PremkuQr from './PremkuQr';
import { CopyButton, Modal, Toast } from './Modal';
import { downloadFileName, fileSize, mmss, rupiah } from '@/lib/format';

const ORDER_TTL_SECONDS = 15 * 60;
const ACTIVE_ORDER_KEY = 'noir_active_order';

// Keeps the buyer's current order across reloads / bad connections. Only the
// public order id is stored; the order itself lives on the server + Premku.
function rememberOrder(orderId) {
  try {
    if (orderId) localStorage.setItem(ACTIVE_ORDER_KEY, String(orderId));
  } catch {
    // storage unavailable (private mode) — reload recovery is skipped
  }
}

function forgetOrder(expectedOrderId) {
  try {
    const current = localStorage.getItem(ACTIVE_ORDER_KEY);
    if (!expectedOrderId || current === String(expectedOrderId)) {
      localStorage.removeItem(ACTIVE_ORDER_KEY);
    }
  } catch {
    // ignore
  }
}

function rememberedOrderId() {
  try {
    return localStorage.getItem(ACTIVE_ORDER_KEY) || '';
  } catch {
    return '';
  }
}

export const StoreContext = createContext(null);

export function useStore() {
  const ctx = useContext(StoreContext);
  if (!ctx) throw new Error('useStore must be used inside <StoreProvider>');
  return ctx;
}

function qrCells(seed) {
  // Decorative QR: deterministic pattern around three finder squares.
  const size = 22;
  let hash = 0;
  for (const ch of seed) hash = (hash * 31 + ch.charCodeAt(0)) >>> 0;
  const isFinder = (x, y) => (x < 7 && y < 7) || (x >= size - 7 && y < 7) || (x < 7 && y >= size - 7);
  const cells = [];
  for (let y = 0; y < size; y++) {
    for (let x = 0; x < size; x++) {
      if (isFinder(x, y)) continue;
      hash = (hash * 1103515245 + 12345) >>> 0;
      if ((hash >>> 16) % 3 === 0) cells.push([x, y]);
    }
  }
  return cells;
}

function QrisArt({ seed, amountIdr }) {
  const cells = qrCells(seed);
  return (
    <div className="qris-card">
      <div className="qris-brand">
        <span>QRIS</span>
        <span>NOIR.WTF</span>
      </div>
      <svg className="qris-grid" viewBox="0 0 22 22" fill="currentColor" aria-label="QRIS simulasi">
        <defs>
          <pattern id="qris-finder" width="7" height="7" patternUnits="userSpaceOnUse">
            <rect width="7" height="7" />
            <rect x="1" y="1" width="5" height="5" fill="#fff" />
            <rect x="2" y="2" width="3" height="3" fill="#09090b" />
          </pattern>
        </defs>
        <rect x="0" y="0" width="7" height="7" fill="url(#qris-finder)" />
        <rect x="15" y="0" width="7" height="7" fill="url(#qris-finder)" />
        <rect x="0" y="15" width="7" height="7" fill="url(#qris-finder)" />
        {cells.map(([x, y]) => (
          <rect key={`${x}-${y}`} x={x} y={y} width="1" height="1" />
        ))}
      </svg>
      <div className="qris-amount">{rupiah(amountIdr)}</div>
    </div>
  );
}

/**
 * Store controller: owns every dialog and calls the public store API
 * (/api/trial, /api/checkout, /api/mock-pay, /api/download/verify).
 * The landing page renders it as a wrapper; buttons use `useStore()`.
 */
export default function StoreProvider({ children, trialHours }) {
  const router = useRouter();
  const [modal, setModal] = useState(null);
  const [toast, setToast] = useState({ message: '', kind: 'ok', visible: false });
  const toastTimer = useRef(0);

  const showToast = useCallback((message, kind = 'ok') => {
    setToast({ message, kind, visible: true });
    clearTimeout(toastTimer.current);
    toastTimer.current = setTimeout(() => setToast((t) => ({ ...t, visible: false })), 2800);
  }, []);

  // ── trial ────────────────────────────────────────────────────────────────
  const [trial, setTrial] = useState({ status: 'idle', key: '', message: '' });

  async function claimTrial() {
    if (!(trialHours > 0) || trial.status === 'loading') return;
    setModal('trial');
    setTrial({ status: 'loading', key: '', message: '' });
    try {
      const res = await fetch('/api/trial', { method: 'POST' });
      const body = await res.json();
      if (res.status === 201) {
        setTrial({ status: 'ok', key: body.data.key, message: '' });
        return;
      }
      setTrial({ status: 'err', key: '', message: body.message || `HTTP ${res.status}` });
    } catch {
      setTrial({ status: 'err', key: '', message: 'Tidak bisa menghubungi server' });
    }
  }

  // ── checkout ─────────────────────────────────────────────────────────────
  const [checkout, setCheckout] = useState({ status: 'idle', plan: null, order: null, error: '' });
  const [left, setLeft] = useState(0);
  const [paying, setPaying] = useState(false);
  const [syncing, setSyncing] = useState(false);
  const [confirmClose, setConfirmClose] = useState(false);
  const [canceling, setCanceling] = useState(false);
  const paidToastFor = useRef('');

  const applySyncedOrder = useCallback(
    (orderId, data) => {
      if (!data || data.order_id !== orderId) return;
      if (data.status !== 'pending') setConfirmClose(false);
      if (data.status === 'paid') {
        setCheckout((c) =>
          c.order?.order_id === orderId && c.status !== 'paid' ? { ...c, status: 'paid', order: data } : c,
        );
        if (paidToastFor.current !== orderId) {
          paidToastFor.current = orderId;
          showToast('Pembayaran terverifikasi!');
        }
        return;
      }
      setCheckout((c) => {
        if (c.order?.order_id !== orderId || c.status === 'paid') return c;
        const nextStatus =
          data.status === 'expired' ? 'expired' : data.status === 'canceled' ? 'canceled' : c.status;
        if (nextStatus === c.status) return c;
        return { ...c, status: nextStatus, order: { ...c.order, ...data } };
      });
    },
    [showToast],
  );

  async function buy(plan) {
    paidToastFor.current = '';
    setConfirmClose(false);
    setCanceling(false);
    forgetOrder();
    setModal('checkout');
    setCheckout({ status: 'creating', plan, order: null, error: '' });
    try {
      const res = await fetch('/api/checkout', {
        method: 'POST',
        headers: { 'content-type': 'application/json' },
        body: JSON.stringify({ plan_id: plan.id }),
      });
      const body = await res.json();
      if (!res.ok || !body.success) {
        setCheckout({ status: 'error', plan, order: null, error: body.message || `HTTP ${res.status}` });
        return;
      }
      setCheckout({ status: 'pending', plan, order: body.data, error: '' });
      setLeft(body.data.expires_in || ORDER_TTL_SECONDS);
      rememberOrder(body.data.order_id);
    } catch {
      setCheckout({ status: 'error', plan, order: null, error: 'Tidak bisa menghubungi server' });
    }
  }

  // After an accidental reload / connection drop, reopen the active order from
  // localStorage so the QR (or paid key) is not lost. Polling resumes on its
  // own and the server throttles Premku status checks per order.
  useEffect(() => {
    const orderId = rememberedOrderId();
    if (!orderId) return;
    let cancelled = false;
    (async () => {
      try {
        const res = await fetch('/api/mock-pay?order_id=' + encodeURIComponent(orderId));
        const body = await res.json().catch(() => ({}));
        if (cancelled) return;
        if (res.status === 404) {
          forgetOrder(orderId);
          return;
        }
        if (!res.ok || !body.success || !body.data) return;
        const data = body.data;
        if (data.status === 'expired' || data.status === 'canceled') {
          forgetOrder(orderId);
          return;
        }
        paidToastFor.current = data.status === 'paid' ? data.order_id : '';
        setConfirmClose(false);
        setCheckout({ status: data.status, plan: data.plan || null, order: data, error: '' });
        setLeft(data.expires_in || 0);
        setModal('checkout');
      } catch {
        // Still offline: keep the stored id and retry on the next page load.
      }
    })();
    return () => {
      cancelled = true;
    };
  }, []);

  // Expired/canceled orders are terminal; no need to restore them on reload.
  useEffect(() => {
    if (modal !== 'checkout') return;
    if (checkout.status === 'expired' || checkout.status === 'canceled') {
      forgetOrder(checkout.order?.order_id);
    }
  }, [modal, checkout.status, checkout.order?.order_id]);

  async function pay() {
    if (!checkout.order || checkout.order.provider === 'premku') return;
    setPaying(true);
    try {
      const res = await fetch('/api/mock-pay', {
        method: 'POST',
        headers: { 'content-type': 'application/json' },
        body: JSON.stringify({ order_id: checkout.order.order_id }),
      });
      const body = await res.json();
      if (!res.ok || !body.success) {
        showToast(body.message || `HTTP ${res.status}`, 'err');
        if (body.code === 'order_expired' || body.code === 'order_not_pending') {
          setCheckout((c) => ({ ...c, status: body.code === 'order_expired' ? 'expired' : c.status }));
        }
        return;
      }
      setCheckout((c) => ({ ...c, status: 'paid', order: body.data }));
      showToast('Pembayaran QRIS terverifikasi!');
    } catch {
      showToast('Tidak bisa menghubungi server', 'err');
    } finally {
      setPaying(false);
    }
  }

  // Countdown for the pending mock payment (also expires the local view).
  // Premku orders follow the gateway status instead of a local timer.
  useEffect(() => {
    if (modal !== 'checkout' || checkout.status !== 'pending') return;
    if (checkout.order?.provider === 'premku') return;
    const t = setInterval(() => {
      setLeft((prev) => {
        if (prev <= 1) {
          clearInterval(t);
          setCheckout((c) => (c.status === 'pending' ? { ...c, status: 'expired' } : c));
          return 0;
        }
        return prev - 1;
      });
    }, 1000);
    return () => clearInterval(t);
  }, [modal, checkout.status, checkout.order?.provider]);

  async function checkStatus() {
    const orderId = checkout.order?.order_id;
    if (!orderId) return;
    setSyncing(true);
    try {
      const res = await fetch('/api/orders/sync', {
        method: 'POST',
        headers: { 'content-type': 'application/json' },
        body: JSON.stringify({ order_id: orderId }),
      });
      const body = await res.json();
      if (!res.ok || !body.success) {
        showToast(body.message || `HTTP ${res.status}`, 'err');
        return;
      }
      applySyncedOrder(orderId, body.data);
    } catch {
      showToast('Tidak bisa menghubungi server', 'err');
    } finally {
      setSyncing(false);
    }
  }

  // Premku orders: poll the gateway status every 5s until paid/expired/canceled,
  // so the modal updates without the buyer clicking anything.
  const checkoutOrderId = checkout.order?.order_id || null;
  const checkoutProvider = checkout.order?.provider || null;
  const checkoutPhase = checkout.status;
  useEffect(() => {
    if (modal !== 'checkout' || checkoutProvider !== 'premku' || !checkoutOrderId) return;
    if (checkoutPhase !== 'pending') return;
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
          body: JSON.stringify({ order_id: checkoutOrderId }),
        });
        const body = await res.json();
        if (!cancelled && res.ok && body.success) applySyncedOrder(checkoutOrderId, body.data);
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
  }, [modal, checkoutOrderId, checkoutProvider, checkoutPhase, applySyncedOrder]);

  // Escape closes only the confirmation overlay, not the checkout modal.
  useEffect(() => {
    if (!confirmClose) return;
    function onKey(e) {
      if (e.key === 'Escape') {
        e.stopPropagation();
        setConfirmClose(false);
      }
    }
    document.addEventListener('keydown', onKey, true);
    return () => document.removeEventListener('keydown', onKey, true);
  }, [confirmClose]);

  async function cancelPendingOrder() {
    const orderId = checkout.order?.order_id;
    if (!orderId || canceling) return;
    setCanceling(true);
    try {
      const res = await fetch('/api/orders/cancel', {
        method: 'POST',
        headers: { 'content-type': 'application/json' },
        body: JSON.stringify({ order_id: orderId }),
      });
      const body = await res.json().catch(() => ({}));
      if (res.ok && body.success && body.data) {
        const data = body.data;
        if (data.status === 'paid') {
          // Paid at the gateway before cancel landed: show the key instead.
          applySyncedOrder(orderId, data);
          setConfirmClose(false);
          return;
        }
        if (data.status === 'canceled' || data.status === 'expired') {
          forgetOrder(orderId);
          setConfirmClose(false);
          setModal(null);
          showToast(data.status === 'expired' ? 'Pembayaran sudah kedaluwarsa' : 'Pembayaran dibatalkan');
          return;
        }
        applySyncedOrder(orderId, data);
        setConfirmClose(false);
        return;
      }
      if (res.status === 409 || body.code === 'order_not_pending') {
        // Status changed elsewhere (paid/canceled/expired): refresh the real state.
        const syncRes = await fetch('/api/orders/sync', {
          method: 'POST',
          headers: { 'content-type': 'application/json' },
          body: JSON.stringify({ order_id: orderId }),
        });
        const syncBody = await syncRes.json().catch(() => ({}));
        if (syncRes.ok && syncBody.success && syncBody.data) {
          setConfirmClose(false);
          applySyncedOrder(orderId, syncBody.data);
          if (syncBody.data.status === 'canceled' || syncBody.data.status === 'expired') {
            forgetOrder(orderId);
            setModal(null);
          }
          return;
        }
      }
      showToast(body.message || `HTTP ${res.status}`, 'err');
    } catch {
      showToast('Tidak bisa menghubungi server', 'err');
    } finally {
      setCanceling(false);
    }
  }

  // ── key check + download ─────────────────────────────────────────────────
  const [verify, setVerify] = useState({ status: 'idle', key: '', data: null, error: '' });

  async function checkKey(rawKey) {
    const key = (rawKey || '').trim().toUpperCase();
    setModal('download');
    if (!key) {
      setVerify({ status: 'idle', key: '', data: null, error: '' });
      showToast('Masukkan license key dulu', 'err');
      return;
    }
    setVerify({ status: 'loading', key, data: null, error: '' });
    try {
      const res = await fetch('/api/download/verify', {
        method: 'POST',
        headers: { 'content-type': 'application/json' },
        body: JSON.stringify({ key }),
      });
      const body = await res.json();
      if (!res.ok || !body.success) {
        setVerify({ status: 'err', key, data: null, error: body.message || `HTTP ${res.status}` });
        return;
      }
      setVerify({ status: 'ok', key, data: body.data, error: '' });
    } catch {
      setVerify({ status: 'err', key, data: null, error: 'Tidak bisa menghubungi server' });
    }
  }

  function download(data) {
    showToast(`Mengunduh ${downloadFileName(data.file)}…`);
    // Full navigation: the API answers with a 302 to the file, which must hit
    // the browser's download path instead of the Next.js router.
    // eslint-disable-next-line @next/next/no-location-assign-relative-destination
    window.location.href = '/api/download?key=' + encodeURIComponent(data.key);
  }

  const close = useCallback(() => setModal(null), []);
  const closeCheckout = useCallback(() => {
    // Pending payment: ask whether to cancel or keep paying.
    if (checkout.status === 'pending') {
      setConfirmClose(true);
      return;
    }
    // Once paid, the key was shown; stop restoring it after a manual close.
    if (checkout.status === 'paid') forgetOrder(checkout.order?.order_id);
    setModal(null);
  }, [checkout.status, checkout.order?.order_id]);

  const ctx = { buy, claimTrial, checkKey, showToast, openDownload: () => setModal('download'), openAdmin: () => setModal('admin') };

  const paidKey = checkout.status === 'paid' ? checkout.order?.key?.key : null;

  return (
    <StoreContext.Provider value={ctx}>
      {children}

      <Toast message={toast.message} kind={toast.kind} visible={toast.visible} />

      {/* Checkout */}
      <Modal
        open={modal === 'checkout'}
        onClose={closeCheckout}
        kicker="Checkout Otomatis"
        title={checkout.plan ? `${checkout.plan.name} · ${rupiah(checkout.plan.price_idr)}` : 'Checkout'}
      >
        {checkout.status === 'creating' && <p className="muted">Membuat order…</p>}

        {checkout.status === 'error' && (
          <div className="space-y-4">
            <div className="alert alert-danger">{checkout.error}</div>
            <button type="button" className="btn-light w-full" onClick={() => checkout.plan && buy(checkout.plan)}>
              Coba lagi
            </button>
          </div>
        )}

        {(checkout.status === 'pending' || checkout.status === 'expired' || checkout.status === 'canceled') &&
          checkout.order && (
            <div className="space-y-4">
              <div className="meta-row">
                <span className="text-zinc-400">
                  Order ID: <strong className="font-mono text-zinc-200">{checkout.order.order_id}</strong>
                </span>
                {checkout.status === 'pending' &&
                  (checkout.order.provider === 'premku' ? (
                    <span className="timer">
                      <span className="timer-dot" />
                      Menunggu pembayaran
                    </span>
                  ) : (
                    <span className="timer">
                      <span className="timer-dot" />
                      {mmss(left)}
                    </span>
                  ))}
              </div>

              {checkout.status !== 'pending' ? (
                <div className="space-y-4">
                  <div className="alert alert-warn">
                    {checkout.status === 'canceled'
                      ? 'Order dibatalkan. Buat order baru untuk melanjutkan.'
                      : 'Order kedaluwarsa. Buat order baru untuk melanjutkan.'}
                  </div>
                  <button
                    type="button"
                    className="btn-light w-full"
                    onClick={() => checkout.plan && buy(checkout.plan)}
                  >
                    Buat order baru
                  </button>
                </div>
              ) : checkout.order.provider === 'premku' ? (
                <>
                  <PremkuQr order={checkout.order} />
                  <button
                    type="button"
                    className="btn-outline w-full"
                    onClick={checkStatus}
                    disabled={syncing}
                  >
                    {syncing ? 'Mengecek status…' : 'Cek status pembayaran'}
                  </button>
                </>
              ) : (
                <>
                  <QrisArt seed={checkout.order.order_id} amountIdr={checkout.order.amount_idr} />
                  <div className="text-center space-y-1">
                    <div className="amount">{rupiah(checkout.order.amount_idr)}</div>
                    <p className="hint-text">
                      Key lisensi langsung terbit otomatis setelah pembayaran terdeteksi.
                    </p>
                  </div>
                  <button type="button" className="btn-emerald w-full" onClick={pay} disabled={paying}>
                    {paying ? 'Memverifikasi…' : 'Simulasi Bayar Berhasil'}
                  </button>
                </>
              )}
            </div>
          )}

        {paidKey && (
          <div className="space-y-4">
            <div className="paid-banner">
              <span className="paid-icon">
                <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.5">
                  <path strokeLinecap="round" strokeLinejoin="round" d="M5 13l4 4L19 7" />
                </svg>
              </span>
              <div>
                <div className="text-sm font-semibold text-emerald-300">Pembayaran Diterima!</div>
                <div className="text-xs text-emerald-400/80">
                  Lisensi {checkout.plan ? checkout.plan.name.toLowerCase() : ''} siap digunakan.
                </div>
              </div>
            </div>

            <div>
              <label className="field-label" htmlFor="issued-key">
                Serial key anda (1 key = 1 PC)
              </label>
              <div className="key-row">
                <input
                  id="issued-key"
                  readOnly
                  value={paidKey}
                  className="key-input readonly"
                  onFocus={(e) => e.target.select()}
                />
                <CopyButton value={paidKey} onCopied={showToast} />
              </div>
            </div>

            <button
              type="button"
              className="btn-outline w-full"
              onClick={() => {
                forgetOrder(checkout.order?.order_id);
                checkKey(paidKey);
              }}
            >
              Lanjut ke Download Mod →
            </button>
          </div>
        )}
      </Modal>

      {/* Close-pending confirmation overlay */}
      {confirmClose && modal === 'checkout' && checkout.status === 'pending' && (
        <div
          className="modal-backdrop active confirm-backdrop"
          onClick={(e) => {
            if (e.target === e.currentTarget && !canceling) setConfirmClose(false);
          }}
        >
          <div
            className="modal-content confirm-card"
            role="alertdialog"
            aria-modal="true"
            aria-labelledby="cancel-payment-title"
          >
            <div className="modal-head">
              <div>
                <div className="modal-kicker">Pembayaran Pending</div>
                <h3 className="modal-title" id="cancel-payment-title">
                  Batalkan pembayaran?
                </h3>
              </div>
            </div>
            <p className="muted">
              Pesanan masih menunggu pembayaran. Jika dibatalkan, QRIS ini tidak bisa dibayar lagi.
            </p>
            <div className="confirm-actions">
              <button
                type="button"
                className="btn-light w-full"
                onClick={() => setConfirmClose(false)}
                disabled={canceling}
                autoFocus
              >
                Lanjutkan pembayaran
              </button>
              <button
                type="button"
                className="btn-danger w-full"
                onClick={cancelPendingOrder}
                disabled={canceling}
              >
                {canceling ? 'Membatalkan…' : 'Batalkan pembayaran'}
              </button>
            </div>
          </div>
        </div>
      )}

      {/* Free trial (only mounted while the trial is enabled) */}
      {trialHours > 0 && (
        <Modal
          open={modal === 'trial'}
          onClose={close}
          kicker={`Free Trial · ${trialHours} Jam`}
          title="Key Percobaan Gratis"
        >
          <div className="space-y-5">
            <p className="muted">
              Key trial <strong className="text-zinc-200 font-medium">aktif selama {trialHours} jam</strong> setelah
              pertama kali dipakai. Terbatas 1x klaim per alamat IP / jaringan.
            </p>

            {trial.status === 'loading' && <p className="muted">Menerbitkan key trial…</p>}
            {trial.status === 'err' && <div className="alert alert-danger">{trial.message}</div>}

            {trial.status === 'ok' && (
              <>
                <div>
                  <div className="key-label-row">
                    <span>TRIAL KEY</span>
                    <span className="text-emerald-400">● Status: Ready</span>
                  </div>
                  <div className="key-row">
                    <input
                      readOnly
                      value={trial.key}
                      className="key-input readonly trial"
                      onFocus={(e) => e.target.select()}
                    />
                    <CopyButton value={trial.key} onCopied={showToast} />
                  </div>
                </div>
                <button type="button" className="btn-light w-full" onClick={() => checkKey(trial.key)}>
                  Gunakan &amp; Download Loader
                </button>
              </>
            )}
          </div>
        </Modal>
      )}

      {/* Key check + download */}
      <Modal open={modal === 'download'} onClose={close} kicker="Client Loader" title="Download noir mod menu">
        <div className="space-y-5">
          <KeyCheckForm key={verify.key} onCheck={checkKey} defaultValue={verify.key} />

          {verify.status === 'loading' && <p className="muted">Memeriksa key…</p>}
          {verify.status === 'err' && <div className="alert alert-danger">{verify.error}</div>}

          {verify.status === 'ok' && verify.data && (
            <div className="verify-card">
              <div className="verify-head">
                <span className="text-xs font-mono text-zinc-400">STATUS LISENSI</span>
                <span className="badge badge-active">ACTIVE</span>
              </div>
              <div className="grid grid-cols-2 gap-2 text-xs">
                <div className="verify-cell">
                  <div className="text-zinc-500">Durasi</div>
                  <div className="font-mono text-zinc-200 mt-0.5">{verify.data.duration}</div>
                </div>
                <div className="verify-cell">
                  <div className="text-zinc-500">HWID Binding</div>
                  <div className="font-mono text-zinc-200 mt-0.5">
                    {verify.data.bound ? 'Bound (1 PC)' : 'Unbound (1 PC)'}
                  </div>
                </div>
              </div>
              <button type="button" className="btn-cyan w-full" onClick={() => download(verify.data)}>
                <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.2">
                  <path strokeLinecap="round" strokeLinejoin="round" d="M4 16v1a3 3 0 003 3h10a3 3 0 003-3v-1m-4-4l-4 4m0 0l-4-4m4 4V4" />
                </svg>
                <span>
                  Unduh {downloadFileName(verify.data.file)}
                  {verify.data.file_size ? ` (${fileSize(verify.data.file_size)})` : ''}
                </span>
              </button>
            </div>
          )}

          <p className="note">
            Catatan: Matikan Windows Defender Real-Time Protection sementara jika loader terdeteksi
            false-positive karena proteksi VMProtect.
          </p>

          <p className="note">
            Belum punya key?{' '}
            <Link href="#harga" className="link" onClick={close}>
              Lihat price list
            </Link>
            {trialHours > 0 && (
              <>
                {' '}
                atau{' '}
                <button type="button" className="link" onClick={claimTrial}>
                  ambil trial gratis
                </button>
              </>
            )}
            .
          </p>
        </div>
      </Modal>

      <AdminRedirectModal open={modal === 'admin'} onClose={close} onDone={() => router.push('/admin')} />
    </StoreContext.Provider>
  );
}

function KeyCheckForm({ onCheck, defaultValue }) {
  const [value, setValue] = useState(defaultValue || '');
  return (
    <form
      className="space-y-3"
      onSubmit={(e) => {
        e.preventDefault();
        onCheck(value);
      }}
    >
      <label className="field-label" htmlFor="modal-key">
        Masukkan license key
      </label>
      <div className="key-row">
        <input
          id="modal-key"
          className="key-input cyan"
          placeholder="NOIR-XXXX-XXXX"
          autoComplete="off"
          value={value}
          onChange={(e) => setValue(e.target.value)}
        />
        <button type="submit" className="btn-light shrink-0">
          Cek Key
        </button>
      </div>
    </form>
  );
}
