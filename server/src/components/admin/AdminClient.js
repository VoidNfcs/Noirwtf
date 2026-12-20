'use client';

import AdminTabs from '@/components/admin/AdminTabs';
import ConfirmDialog from '@/components/admin/ConfirmDialog';
import EditDialog from '@/components/admin/EditDialog';
import FilterPills from '@/components/admin/FilterPills';
import GenerateDialog from '@/components/admin/GenerateDialog';
import KeysTable from '@/components/admin/KeysTable';
import KpiStrip from '@/components/admin/KpiStrip';
import OrdersTable from '@/components/admin/OrdersTable';
import Pager from '@/components/admin/Pager';
import PlansPanel from '@/components/admin/PlansPanel';
import SettingsTab from '@/components/admin/SettingsTab';
import TokenGate from '@/components/admin/TokenGate';
import { Toast } from '@/components/store/Modal';
import { ApiError, apiFetch, setToken, storedToken } from '@/lib/admin-client';
import { keyState } from '@/lib/stats-client';
import Link from 'next/link';
import { useCallback, useEffect, useMemo, useRef, useState } from 'react';

const PAGE_SIZES = [25, 50, 100, 200];
const ORDER_PAGE = 100;
const POLL_INTERVAL_MS = 30_000;
const KEY_FILTERS = [
  { id: 'ALL', label: 'All' },
  { id: 'ACTIVE', label: 'Active' },
  { id: 'TRIAL', label: 'Trial' },
  { id: 'EXPIRED', label: 'Expired' },
  { id: 'REVOKED', label: 'Revoked' },
];
const ORDER_FILTERS = [
  { id: 'ALL', label: 'All Orders' },
  { id: 'PAID', label: 'Paid' },
  { id: 'PENDING', label: 'Pending' },
  { id: 'EXPIRED', label: 'Expired' },
];

const SESSION_EXPIRED = 'Sesi berakhir atau token tidak valid — masukkan token admin lagi.';
const ADMIN_DISABLED = 'Panel admin dinonaktifkan di server — token admin belum dikonfigurasi.';

function LoadingPanel({ label = 'Memuat data…' }) {
  return (
    <div className="surface-card admin-loading" role="status" aria-live="polite">
      <span className="admin-loading-spinner" aria-hidden="true" />
      <span>{label}</span>
    </div>
  );
}

function ErrorPanel({ message, onRetry }) {
  return (
    <div className="surface-card admin-loading admin-error-panel" role="alert">
      <span className="admin-error-title">Gagal memuat data</span>
      <span className="field-error">{message || 'Terjadi kesalahan saat menghubungi server.'}</span>
      <button type="button" className="btn-ghost btn-compact" onClick={onRetry}>
        Coba lagi
      </button>
    </div>
  );
}

export default function AdminClient() {
  const [status, setStatus] = useState('Masukkan admin token untuk mulai mengelola keys.');
  const [statusKind, setStatusKind] = useState('');
  const [loggedIn, setLoggedIn] = useState(false);
  const [tab, setTab] = useState('keys');
  const [syncedAt, setSyncedAt] = useState(0);

  // Keys tab.
  const [q, setQ] = useState('');
  const [limit, setLimit] = useState(50);
  const [offset, setOffset] = useState(0);
  const [total, setTotal] = useState(0);
  const [rows, setRows] = useState([]);
  const [keyFilter, setKeyFilter] = useState('ALL');
  const [editing, setEditing] = useState(null);
  const [generateOpen, setGenerateOpen] = useState(false);
  const [keysLoading, setKeysLoading] = useState(false);
  const [busyKey, setBusyKey] = useState('');

  // Orders tab.
  const [orders, setOrders] = useState([]);
  const [orderTotal, setOrderTotal] = useState(0);
  const [orderOffset, setOrderOffset] = useState(0);
  const [orderFilter, setOrderFilter] = useState('');
  const [ordersLoading, setOrdersLoading] = useState(false);
  const [busyOrder, setBusyOrder] = useState('');

  // Prices / settings tabs.
  const [plans, setPlans] = useState([]);
  const [plansLoaded, setPlansLoaded] = useState(false);
  const [plansLoading, setPlansLoading] = useState(false);
  const [plansError, setPlansError] = useState('');
  const [settings, setSettings] = useState(null);
  const [settingsLoading, setSettingsLoading] = useState(false);
  const [settingsError, setSettingsError] = useState('');

  // Server-side KPI aggregates (undefined = not loaded yet).
  const [stats, setStats] = useState(undefined);

  // Confirm dialog for destructive actions.
  const [confirm, setConfirm] = useState(null);
  const [confirmBusy, setConfirmBusy] = useState(false);
  const [confirmError, setConfirmError] = useState('');

  // Toast.
  const [toast, setToast] = useState({ message: '', kind: 'ok', visible: false });
  const toastTimer = useRef(0);

  // "Now" for expiry countdowns; advanced by every keys load / poll tick.
  const [now, setNow] = useState(0);

  // Header refresh state.
  const [refreshing, setRefreshing] = useState(false);

  // Stale-response guards (one sequence counter per resource).
  const keysSeq = useRef(0);
  const ordersSeq = useRef(0);
  const statsSeq = useRef(0);
  const plansSeq = useRef(0);
  const settingsSeq = useRef(0);
  const searchTimer = useRef(0);
  const pollBusy = useRef(false);

  const showToast = useCallback((message, kind = 'ok') => {
    setToast({ message, kind, visible: true });
    clearTimeout(toastTimer.current);
    toastTimer.current = setTimeout(() => setToast((t) => ({ ...t, visible: false })), 2800);
  }, []);

  useEffect(() => () => clearTimeout(toastTimer.current), []);

  // Status line. Success messages stay quiet on purpose: a routine reload
  // after an action must not overwrite that action's toast. Errors always
  // toast so a failed request is never silent.
  const setStatusLine = useCallback(
    (message, kind = '') => {
      setStatus(message);
      setStatusKind(kind);
      if (kind === 'err') showToast(message, 'err');
    },
    [showToast],
  );

  const resetWorkspace = useCallback(() => {
    keysSeq.current++;
    ordersSeq.current++;
    statsSeq.current++;
    plansSeq.current++;
    settingsSeq.current++;
    pollBusy.current = false;
    setRows([]);
    setTotal(0);
    setKeysLoading(false);
    setBusyKey('');
    setOrders([]);
    setOrderTotal(0);
    setOrdersLoading(false);
    setBusyOrder('');
    setStats(undefined);
    setPlans([]);
    setPlansLoaded(false);
    setPlansLoading(false);
    setPlansError('');
    setSettings(null);
    setSettingsLoading(false);
    setSettingsError('');
    setEditing(null);
    setGenerateOpen(false);
    setConfirm(null);
    setConfirmError('');
    setConfirmBusy(false);
    setRefreshing(false);
  }, []);

  /** Locks the workspace again (auth error or manual clear). */
  const lock = useCallback(
    (message, kind = 'err') => {
      resetWorkspace();
      setLoggedIn(false);
      if (message) {
        setStatus(message);
        setStatusKind(kind);
        if (kind === 'err') showToast(message, 'err');
      }
    },
    [resetWorkspace, showToast],
  );

  /** Central error reporter: 401/503 lock the workspace, everything else toasts. */
  const reportError = useCallback(
    (err) => {
      if (err instanceof ApiError && err.auth) {
        lock(err.status === 503 ? ADMIN_DISABLED : SESSION_EXPIRED, 'err');
        return true;
      }
      setStatusLine(err?.message || 'Terjadi kesalahan', 'err');
      return false;
    },
    [lock, setStatusLine],
  );

  // ── loaders ────────────────────────────────────────────────────────────────
  const loadKeys = useCallback(
    async (nextOffset, nextQ, nextLimit, { quiet = false } = {}) => {
      const seq = ++keysSeq.current;
      if (!quiet) setKeysLoading(true);
      const params = new URLSearchParams({ limit: String(nextLimit), offset: String(nextOffset) });
      if (nextQ) params.set('q', nextQ);
      try {
        const body = await apiFetch('/keys?' + params.toString());
        if (seq !== keysSeq.current) return { ok: false, stale: true };
        setTotal(body.total || 0);
        setRows(body.data || []);
        setNow(Date.now());
        setSyncedAt(Date.now());
        if (!quiet) setStatusLine(`Terhubung · ${body.total || 0} key`, 'ok');
        return { ok: true, body };
      } catch (err) {
        if (seq !== keysSeq.current) return { ok: false, stale: true };
        reportError(err);
        return { ok: false, error: err };
      } finally {
        if (seq === keysSeq.current) setKeysLoading(false);
      }
    },
    [reportError, setStatusLine],
  );

  const loadOrders = useCallback(
    async (nextOffset, statusFilter, { quiet = false } = {}) => {
      const seq = ++ordersSeq.current;
      if (!quiet) setOrdersLoading(true);
      const params = new URLSearchParams({ limit: String(ORDER_PAGE), offset: String(nextOffset) });
      if (statusFilter) params.set('status', statusFilter.toLowerCase());
      try {
        const body = await apiFetch('/orders?' + params.toString());
        if (seq !== ordersSeq.current) return { ok: false, stale: true };
        setOrderTotal(body.total || 0);
        setOrders(body.data || []);
        setSyncedAt(Date.now());
        return { ok: true, body };
      } catch (err) {
        if (seq !== ordersSeq.current) return { ok: false, stale: true };
        reportError(err);
        return { ok: false, error: err };
      } finally {
        if (seq === ordersSeq.current) setOrdersLoading(false);
      }
    },
    [reportError],
  );

  const loadStats = useCallback(async () => {
    const seq = ++statsSeq.current;
    try {
      const body = await apiFetch('/stats?recent=1');
      if (seq !== statsSeq.current) return { ok: false, stale: true };
      setStats(body.data);
      return { ok: true, body };
    } catch (err) {
      if (seq === statsSeq.current) reportError(err);
      return { ok: false, error: err };
    }
  }, [reportError]);

  const loadPlans = useCallback(async () => {
    const seq = ++plansSeq.current;
    setPlansLoading(true);
    setPlansError('');
    try {
      const body = await apiFetch('/plans');
      if (seq !== plansSeq.current) return false;
      setPlans(body.data || []);
      setPlansLoaded(true);
      return true;
    } catch (err) {
      if (seq === plansSeq.current) {
        setPlansError(err?.message || 'Gagal memuat daftar harga');
        reportError(err);
      }
      return false;
    } finally {
      if (seq === plansSeq.current) setPlansLoading(false);
    }
  }, [reportError]);

  const loadSettings = useCallback(async () => {
    const seq = ++settingsSeq.current;
    setSettingsLoading(true);
    setSettingsError('');
    try {
      const body = await apiFetch('/settings');
      if (seq !== settingsSeq.current) return false;
      setSettings(body.data);
      return true;
    } catch (err) {
      if (seq === settingsSeq.current) {
        setSettingsError(err?.message || 'Gagal memuat settings');
        reportError(err);
      }
      return false;
    } finally {
      if (seq === settingsSeq.current) setSettingsLoading(false);
    }
  }, [reportError]);

  const loadPrices = useCallback(
    () => Promise.all([loadPlans(), loadSettings()]),
    [loadPlans, loadSettings],
  );

  // ── actions requiring auth guard ───────────────────────────────────────────
  const guardAction = useCallback(
    (err) => {
      if (err instanceof ApiError && err.auth) {
        lock(err.status === 503 ? ADMIN_DISABLED : SESSION_EXPIRED, 'err');
        return true;
      }
      return false;
    },
    [lock],
  );

  const connected = useCallback(
    async (firstStats) => {
      // Fetch the first page + orders before revealing the workspace so the
      // workspace never paints with stale or zeroed numbers.
      setOffset(0);
      setOrderOffset(0);
      setStats(firstStats);
      const [keysRes, ordersRes] = await Promise.all([
        loadKeys(0, q, limit, { quiet: true }),
        loadOrders(0, orderFilter, { quiet: true }),
      ]);
      if (!keysRes.ok || !ordersRes.ok) {
        const failed = keysRes.ok ? ordersRes : keysRes;
        if (!(failed.error instanceof ApiError && failed.error.auth)) {
          setStatusLine(failed.error?.message || 'Gagal memuat data admin', 'err');
        }
        return false;
      }
      setLoggedIn(true);
      return true;
    },
    [loadKeys, loadOrders, q, limit, orderFilter, setStatusLine],
  );

  function cleared() {
    setToken('');
    lock(null);
    setStatusLine('Sesi dikunci & token dihapus', '');
    showToast('Sesi dikunci & token dihapus');
  }

  // ── key actions ────────────────────────────────────────────────────────────
  async function onGenerate(payload) {
    try {
      const body = await apiFetch('/keys', { method: 'POST', body: payload });
      const created = body.data?.keys || [];
      setOffset(0);
      await Promise.all([loadKeys(0, q, limit, { quiet: true }), loadStats()]);
      showToast(
        `${created.length} key baru dibuat${payload.note ? ' · ' + payload.note : ''}`,
      );
      return body;
    } catch (err) {
      guardAction(err);
      throw err;
    }
  }

  async function onEditSave(key, payload) {
    try {
      await apiFetch('/keys/' + encodeURIComponent(key), { method: 'PATCH', body: payload });
      showToast('Key diperbarui: ' + key);
      await Promise.all([loadKeys(offset, q, limit, { quiet: true }), loadStats()]);
    } catch (err) {
      guardAction(err);
      throw err;
    }
  }

  async function runKeyAction(action, k) {
    if (busyKey) return;
    setBusyKey(k.key);
    try {
      if (action === 'revoke') {
        await apiFetch('/keys/' + encodeURIComponent(k.key) + '/revoke', { method: 'POST' });
        showToast('Key dibekukan: ' + k.key);
      } else if (action === 'unban') {
        await apiFetch('/keys/' + encodeURIComponent(k.key) + '/unrevoke', { method: 'POST' });
        showToast('Key dipulihkan: ' + k.key);
      } else if (action === 'reset') {
        await apiFetch('/keys/' + encodeURIComponent(k.key) + '/reset-hwid', { method: 'POST' });
        showToast('HWID di-reset: ' + k.key);
      } else if (action === 'extend') {
        // Append one day to the current expiry (or start from now if none).
        const base = k.expires_at ? Math.max(Date.parse(k.expires_at), Date.now()) : Date.now();
        const days = Math.max(
          0.01,
          Math.round(((base + 86_400_000 - Date.now()) / 86_400_000) * 1000) / 1000,
        );
        await apiFetch('/keys/' + encodeURIComponent(k.key), {
          method: 'PATCH',
          body: { duration_days: days },
        });
        showToast('Masa aktif +1 hari: ' + k.key);
      } else if (action === 'delete') {
        await apiFetch('/keys/' + encodeURIComponent(k.key), { method: 'DELETE' });
        showToast('Key dihapus: ' + k.key);
        let nextOffset = offset;
        if (offset > 0 && rows.length === 1) {
          nextOffset = Math.max(0, offset - limit);
          setOffset(nextOffset);
        }
        await Promise.all([loadKeys(nextOffset, q, limit, { quiet: true }), loadStats()]);
        return;
      }
      await Promise.all([loadKeys(offset, q, limit, { quiet: true }), loadStats()]);
    } catch (err) {
      if (guardAction(err)) throw err;
      setStatusLine(err?.message || 'Aksi gagal', 'err');
      throw err;
    } finally {
      setBusyKey('');
    }
  }

  function askConfirm(cfg) {
    setConfirmError('');
    setConfirm(cfg);
  }

  function onAction(action, k) {
    if (action === 'edit') {
      setEditing(k);
      return;
    }
    if (action === 'extend') {
      runKeyAction('extend', k).catch(() => {});
      return;
    }
    if (action === 'ban') {
      if (k.banned) {
        runKeyAction('unban', k).catch(() => {});
        return;
      }
      askConfirm({
        kicker: 'Revoke key',
        title: 'Bekukan key ini?',
        message: 'Key tidak bisa dipakai untuk validasi sampai dipulihkan lewat tombol Restore.',
        detail: k.key,
        confirmLabel: 'Revoke key',
        tone: 'danger',
        run: () => runKeyAction('revoke', k),
      });
      return;
    }
    if (action === 'reset') {
      askConfirm({
        kicker: 'Reset HWID',
        title: 'Lepas ikatan HWID?',
        message: 'Key akan terikat ulang ke PC pertama yang memakainya setelah ini.',
        detail: k.key,
        confirmLabel: 'Reset HWID',
        tone: 'danger',
        run: () => runKeyAction('reset', k),
      });
      return;
    }
    if (action === 'delete') {
      askConfirm({
        kicker: 'Hapus key',
        title: 'Hapus key permanen?',
        message: 'Key dihapus dari database dan tidak bisa dikembalikan.',
        detail: k.key,
        confirmLabel: 'Hapus permanen',
        tone: 'danger',
        run: () => runKeyAction('delete', k),
      });
    }
  }

  async function runCancelOrder(o) {
    if (busyOrder) return;
    setBusyOrder(o.order_id);
    try {
      const body = await apiFetch('/orders/' + encodeURIComponent(o.order_id), { method: 'DELETE' });
      showToast(
        body.data?.status === 'paid'
          ? 'Order sudah dibayar — key diterbitkan: ' + o.order_id
          : 'Order dibatalkan: ' + o.order_id,
      );
      await Promise.all([loadOrders(orderOffset, orderFilter, { quiet: true }), loadStats()]);
    } catch (err) {
      if (guardAction(err)) throw err;
      setStatusLine(err?.message || 'Gagal membatalkan order', 'err');
      throw err;
    } finally {
      setBusyOrder('');
    }
  }

  function onCancelOrder(o) {
    askConfirm({
      kicker: 'Batalkan order',
      title: 'Batalkan order pending?',
      message:
        'Order pending akan ditandai CANCELED. Kalau pembayaran ternyata sudah masuk, key tetap diterbitkan.',
      detail: o.order_id,
      confirmLabel: 'Batalkan order',
      tone: 'danger',
      run: () => runCancelOrder(o),
    });
  }

  async function handleConfirm() {
    if (!confirm || confirmBusy) return;
    setConfirmBusy(true);
    setConfirmError('');
    try {
      await confirm.run();
      setConfirm(null);
    } catch (err) {
      if (err instanceof ApiError && err.auth) setConfirm(null);
      else setConfirmError(err?.message || 'Aksi gagal — coba lagi');
    } finally {
      setConfirmBusy(false);
    }
  }

  function cancelConfirm() {
    if (confirmBusy) return;
    setConfirm(null);
    setConfirmError('');
  }

  async function onSavePlan(id, payload) {
    try {
      const body = await apiFetch('/plans/' + id, { method: 'PATCH', body: payload });
      setPlans((list) => list.map((p) => (p.id === body.data.id ? body.data : p)));
      return body;
    } catch (err) {
      guardAction(err);
      throw err;
    }
  }

  async function onSaveSettings(payload) {
    try {
      const body = await apiFetch('/settings', { method: 'PATCH', body: payload });
      setSettings(body.data);
      showToast('Settings disimpan');
      return body;
    } catch (err) {
      guardAction(err);
      throw err;
    }
  }

  // ── paging / filtering / tabs ──────────────────────────────────────────────
  function changeLimit(next) {
    setLimit(next);
    setOffset(0);
    loadKeys(0, q, next);
  }

  function prevPage() {
    const next = Math.max(0, offset - limit);
    setOffset(next);
    loadKeys(next, q, limit);
  }

  function nextPage() {
    if (offset + limit < total) {
      const next = offset + limit;
      setOffset(next);
      loadKeys(next, q, limit);
    }
  }

  function changeOrderFilter(next) {
    const apiStatus = next === 'ALL' ? '' : next;
    setOrderFilter(apiStatus);
    setOrderOffset(0);
    loadOrders(0, apiStatus);
  }

  function ordersPrev() {
    const next = Math.max(0, orderOffset - ORDER_PAGE);
    setOrderOffset(next);
    loadOrders(next, orderFilter);
  }

  function ordersNext() {
    if (orderOffset + ORDER_PAGE < orderTotal) {
      const next = orderOffset + ORDER_PAGE;
      setOrderOffset(next);
      loadOrders(next, orderFilter);
    }
  }

  function switchTab(next) {
    if (next === tab) return;
    setTab(next);
    if (next === 'keys') {
      loadKeys(offset, q, limit, { quiet: true });
    } else if (next === 'orders') {
      loadOrders(orderOffset, orderFilter, { quiet: true });
    } else if (next === 'prices') {
      if (!plansLoaded || !settings) loadPrices();
    } else if (next === 'settings') {
      if (!settings) loadSettings();
    }
  }

  async function refreshCurrent() {
    if (!loggedIn || refreshing) return;
    setRefreshing(true);
    try {
      const jobs = [loadStats()];
      if (tab === 'keys') jobs.push(loadKeys(offset, q, limit));
      else if (tab === 'orders') jobs.push(loadOrders(orderOffset, orderFilter));
      else if (tab === 'prices') jobs.push(loadPlans(), loadSettings());
      else jobs.push(loadSettings());
      const results = await Promise.all(jobs);
      if (results.every((r) => r !== false && r?.ok !== false)) {
        showToast('Data dimuat ulang');
      }
    } finally {
      setRefreshing(false);
    }
  }

  // Auto-connect on first load when a token is already stored.
  const booted = useRef(false);
  useEffect(() => {
    if (booted.current) return undefined;
    booted.current = true;
    if (!storedToken()) return undefined;
    let cancelled = false;
    (async () => {
      try {
        const probe = await apiFetch('/stats?recent=1');
        if (cancelled) return;
        const ok = await connected(probe.data);
        if (ok && !cancelled) {
          setStatusLine(`Terhubung · ${probe.data?.keys?.total ?? 0} key`, 'ok');
        }
      } catch (err) {
        if (!cancelled) reportError(err);
      }
    })();
    return () => {
      cancelled = true;
    };
  }, [connected, reportError, setStatusLine]);

  // Keep the polling tick on the latest paging/filter state without resetting
  // the interval on every keystroke.
  const paramsRef = useRef({ offset: 0, q: '', limit: 50, orderOffset: 0, orderFilter: '' });
  useEffect(() => {
    paramsRef.current = { offset, q, limit, orderOffset, orderFilter };
  }, [offset, q, limit, orderOffset, orderFilter]);

  // Polling tick: keep the workspace live while connected. Skips hidden tabs
  // and never overlaps with an in-flight poll; refetches the visible page.
  useEffect(() => {
    if (!loggedIn) return undefined;
    async function tick() {
      if (document.hidden || pollBusy.current) return;
      pollBusy.current = true;
      const p = paramsRef.current;
      try {
        await Promise.all([
          loadKeys(p.offset, p.q, p.limit, { quiet: true }),
          loadOrders(p.orderOffset, p.orderFilter, { quiet: true }),
          loadStats(),
        ]);
      } finally {
        pollBusy.current = false;
      }
    }
    const timer = setInterval(tick, POLL_INTERVAL_MS);
    function onVisibility() {
      if (!document.hidden) tick();
    }
    document.addEventListener('visibilitychange', onVisibility);
    return () => {
      clearInterval(timer);
      document.removeEventListener('visibilitychange', onVisibility);
    };
  }, [loggedIn, loadKeys, loadOrders, loadStats]);

  // Debounced search with a stale-response guard inside loadKeys.
  function onSearch(value) {
    setQ(value);
    setOffset(0);
    clearTimeout(searchTimer.current);
    searchTimer.current = setTimeout(() => {
      loadKeys(0, value.trim(), limit, { quiet: true });
    }, 250);
  }

  // ── derived view data ──────────────────────────────────────────────────────
  const visibleKeys = useMemo(
    () => rows.filter((k) => keyFilter === 'ALL' || keyState(k, now) === keyFilter),
    [rows, keyFilter, now],
  );
  const counts = {
    keyCount: stats?.keys?.total ?? total,
    orderCount: stats?.orders?.total ?? orderTotal,
  };
  const pricesBusy = plansLoading || settingsLoading;
  const pricesFailed = Boolean(plansError || settingsError) && (!plansLoaded || !settings);

  return (
    <div className="admin-root">
      <div className="store-ambient" aria-hidden="true">
        <div className="store-noise" />
        <div className="admin-spotlight" />
      </div>

      <div className="admin-shell">
        <header className="admin-header">
          <div className="admin-brand">
            <div className="brand-mark">
              <div className="brand-mark-sheen" />
              <svg
                width="16"
                height="16"
                viewBox="0 0 24 24"
                fill="none"
                stroke="currentColor"
                strokeWidth="2.4"
                strokeLinecap="round"
                strokeLinejoin="round"
                aria-hidden="true"
              >
                <path d="M5 19V5l14 14V5" />
              </svg>
            </div>
            <div className="admin-brand-copy">
              <div className="admin-title-row">
                <h1 className="admin-title">noir · license admin</h1>
                <span className={`conn-badge${loggedIn ? ' on' : ''}`}>
                  <span className={`conn-dot${loggedIn ? ' on' : ''}`} />
                  <span>{loggedIn ? 'Connected' : 'Locked'}</span>
                </span>
              </div>
              <div className="admin-sub">keys, orders &amp; prices · Next.js + PostgreSQL</div>
            </div>
          </div>

          <div className="admin-header-actions">
            <button
              type="button"
              className="btn-ghost btn-compact"
              onClick={refreshCurrent}
              disabled={!loggedIn || refreshing}
              title="Muat ulang data"
            >
              <svg
                width="14"
                height="14"
                viewBox="0 0 24 24"
                fill="none"
                stroke="currentColor"
                strokeWidth="2"
                aria-hidden="true"
              >
                <path
                  strokeLinecap="round"
                  strokeLinejoin="round"
                  d="M4 4v5h.582m15.356 2A8.001 8.001 0 004.582 9m0 0H9m11 11v-5h-.581m0 0a8.003 8.003 0 01-15.357-2m15.357 2H15"
                />
              </svg>
              <span>{refreshing ? 'Memuat…' : 'Refresh'}</span>
            </button>
            <Link href="/" className="btn-ghost btn-compact">
              <svg
                width="14"
                height="14"
                viewBox="0 0 24 24"
                fill="none"
                stroke="currentColor"
                strokeWidth="2"
                aria-hidden="true"
              >
                <path strokeLinecap="round" strokeLinejoin="round" d="M15 19l-7-7 7-7" />
              </svg>
              <span>Toko</span>
            </Link>
          </div>
        </header>

        <TokenGate
          status={status}
          statusKind={statusKind}
          loggedIn={loggedIn}
          onConnected={connected}
          onCleared={cleared}
          onStatus={setStatusLine}
        />

        {loggedIn && (
          <div className="admin-workspace">
            <KpiStrip stats={stats} />

            <AdminTabs tab={tab} onChange={switchTab} counts={counts} syncedAt={syncedAt} />

            {tab === 'keys' && (
              <section
                className="admin-panel"
                role="tabpanel"
                id="panel-keys"
                aria-labelledby="tab-keys"
              >
                <div className="keys-toolbar">
                  <div className="keys-toolbar-left">
                    <div className="search-wrap">
                      <svg
                        viewBox="0 0 24 24"
                        fill="none"
                        stroke="currentColor"
                        strokeWidth="2"
                        aria-hidden="true"
                      >
                        <circle cx="11" cy="11" r="8" />
                        <path d="M21 21l-4.35-4.35" />
                      </svg>
                      <input
                        type="search"
                        className="admin-input search-input"
                        placeholder="Cari key, HWID, atau catatan…"
                        aria-label="Cari key, HWID, atau catatan"
                        value={q}
                        onChange={(e) => onSearch(e.target.value)}
                      />
                    </div>
                    <FilterPills
                      options={KEY_FILTERS}
                      value={keyFilter}
                      onChange={setKeyFilter}
                      label="Filter status key"
                    />
                  </div>

                  <div className="keys-toolbar-right">
                    <select
                      className="admin-select mono"
                      value={limit}
                      onChange={(e) => changeLimit(parseInt(e.target.value, 10))}
                      aria-label="Keys per page"
                    >
                      {PAGE_SIZES.map((n) => (
                        <option key={n} value={n}>
                          {n} / page
                        </option>
                      ))}
                    </select>
                    <button
                      type="button"
                      className="btn-accent generate-btn"
                      onClick={() => setGenerateOpen(true)}
                    >
                      <svg
                        width="16"
                        height="16"
                        viewBox="0 0 24 24"
                        fill="none"
                        stroke="currentColor"
                        strokeWidth="2.4"
                        aria-hidden="true"
                      >
                        <path strokeLinecap="round" strokeLinejoin="round" d="M12 4v16m8-8H4" />
                      </svg>
                      <span>Generate Keys</span>
                    </button>
                  </div>
                </div>

                <KeysTable
                  rows={visibleKeys}
                  onAction={onAction}
                  onCopy={showToast}
                  canExtend
                  now={now}
                  busyKey={busyKey}
                  loading={keysLoading}
                  hasFilter={keyFilter !== 'ALL'}
                  searchQuery={q}
                />

                <div className="table-foot">
                  <span className="note">
                    {visibleKeys.length} tampil · {total} key total
                  </span>
                  <Pager
                    total={total}
                    offset={offset}
                    limit={limit}
                    onPrev={prevPage}
                    onNext={nextPage}
                  />
                </div>
              </section>
            )}

            {tab === 'orders' && (
              <section
                className="admin-panel"
                role="tabpanel"
                id="panel-orders"
                aria-labelledby="tab-orders"
              >
                <div className="keys-toolbar">
                  <FilterPills
                    options={ORDER_FILTERS}
                    value={orderFilter || 'ALL'}
                    onChange={changeOrderFilter}
                    label="Filter status order"
                  />
                  <div className="tab-sync orders-sync">
                    <span className="hero-dot" />
                    <span>Pembayaran QRIS via Premku · cek status otomatis</span>
                  </div>
                </div>

                <OrdersTable
                  orders={orders}
                  total={orderTotal}
                  offset={orderOffset}
                  limit={ORDER_PAGE}
                  onCancel={onCancelOrder}
                  onRefresh={() => loadOrders(orderOffset, orderFilter)}
                  onPrev={ordersPrev}
                  onNext={ordersNext}
                  busyOrder={busyOrder}
                  loading={ordersLoading}
                />
              </section>
            )}

            {tab === 'prices' && (
              <section
                className="admin-panel"
                role="tabpanel"
                id="panel-prices"
                aria-labelledby="tab-prices"
              >
                {pricesFailed ? (
                  <ErrorPanel
                    message={plansError || settingsError}
                    onRetry={() => loadPrices()}
                  />
                ) : !plansLoaded || !settings ? (
                  <LoadingPanel label="Memuat harga & konfigurasi trial…" />
                ) : (
                  <PlansPanel
                    plans={plans}
                    onSave={onSavePlan}
                    settings={settings}
                    onSaveSettings={onSaveSettings}
                    refreshing={pricesBusy}
                  />
                )}
              </section>
            )}

            {tab === 'settings' && (
              <section
                className="admin-panel"
                role="tabpanel"
                id="panel-settings"
                aria-labelledby="tab-settings"
              >
                {settingsError && !settings ? (
                  <ErrorPanel message={settingsError} onRetry={() => loadSettings()} />
                ) : !settings ? (
                  <LoadingPanel label="Memuat settings…" />
                ) : (
                  <SettingsTab settings={settings} onSave={onSaveSettings} />
                )}
              </section>
            )}
          </div>
        )}

        <footer className="admin-footer">
          <span>noir license server</span>
          <span className="mono">PostgreSQL · v2.5.0</span>
        </footer>
      </div>

      <EditDialog
        key={editing?.id ?? 'none'}
        target={editing}
        onClose={() => setEditing(null)}
        onSave={onEditSave}
      />

      <GenerateDialog
        open={generateOpen}
        onClose={() => setGenerateOpen(false)}
        onGenerate={onGenerate}
      />

      <ConfirmDialog
        confirm={confirm}
        busy={confirmBusy}
        error={confirmError}
        onConfirm={handleConfirm}
        onCancel={cancelConfirm}
      />

      <Toast message={toast.message} kind={toast.kind} visible={toast.visible} />
    </div>
  );
}
