'use client';

import AdminTabs from '@/components/admin/AdminTabs';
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
import { apiFetch, storedToken } from '@/lib/admin-client';
import { keyState, summarizeKeys, summarizeOrders } from '@/lib/stats-client';
import Link from 'next/link';
import { useCallback, useEffect, useRef, useState } from 'react';

const PAGE_SIZES = [25, 50, 100, 200];
const ORDER_PAGE = 100;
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

export default function AdminPage() {
  const [status, setStatus] = useState('Paste your ADMIN_TOKEN to manage keys.');
  const [statusKind, setStatusKind] = useState('');
  const [loggedIn, setLoggedIn] = useState(false);
  const [tab, setTab] = useState('keys');

  // Keys tab.
  const [q, setQ] = useState('');
  const [limit, setLimit] = useState(50);
  const [offset, setOffset] = useState(0);
  const [total, setTotal] = useState(0);
  const [rows, setRows] = useState([]);
  const [keyFilter, setKeyFilter] = useState('ALL');
  const [editing, setEditing] = useState(null);
  const [generateOpen, setGenerateOpen] = useState(false);

  // Orders tab.
  const [orders, setOrders] = useState([]);
  const [orderTotal, setOrderTotal] = useState(0);
  const [orderOffset, setOrderOffset] = useState(0);
  const [orderFilter, setOrderFilter] = useState('');

  // Prices / settings tabs.
  const [plans, setPlans] = useState([]);
  const [settings, setSettings] = useState(null);

  // Toast.
  const [toast, setToast] = useState({ message: '', kind: 'ok', visible: false });
  const toastTimer = useRef(0);

  // "Now" for expiry countdowns; advanced by every keys load / poll tick.
  const [now, setNow] = useState(0);

  const showToast = useCallback((message, kind = 'ok') => {
    setToast({ message, kind, visible: true });
    clearTimeout(toastTimer.current);
    toastTimer.current = setTimeout(() => setToast((t) => ({ ...t, visible: false })), 2800);
  }, []);

  // Status line. Success messages stay quiet on purpose: a routine reload
  // after an action must not overwrite that action's toast. Errors always
  // toast so a failed request is never silent.
  const setStatusLine = useCallback(
    (message, kind = '') => {
      setStatus(message);
      setStatusKind(kind);
      if (kind === 'err') showToast(message, 'err');
    },
    [showToast]
  );

  const loadOrders = useCallback(
    async (nextOffset = 0, statusFilter = '') => {
      const params = new URLSearchParams({ limit: String(ORDER_PAGE), offset: String(nextOffset) });
      if (statusFilter) params.set('status', statusFilter.toLowerCase());
      try {
        const body = await apiFetch('/orders?' + params.toString());
        setOrderTotal(body.total || 0);
        setOrders(body.data || []);
      } catch (err) {
        setStatusLine(err.message, 'err');
      }
    },
    [setStatusLine]
  );

  const refresh = useCallback(
    async (nextOffset, nextQ, nextLimit) => {
      const params = new URLSearchParams({ limit: String(nextLimit), offset: String(nextOffset) });
      if (nextQ) params.set('q', nextQ);
      try {
        const body = await apiFetch('/keys?' + params.toString());
        setTotal(body.total || 0);
        setRows(body.data || []);
        setNow(Date.now());
        setStatusLine(`Connected · ${body.total || 0} key(s)`, 'ok');
        return body;
      } catch (err) {
        setStatusLine(err.message, 'err');

        return null;
      }
    },
    [setStatusLine]
  );

  const load = useCallback(
    (nextOffset = offset, nextQ = q, nextLimit = limit) => refresh(nextOffset, nextQ, nextLimit),
    [refresh, offset, q, limit]
  );

  async function loadPlans() {
    const body = await apiFetch('/plans');
    setPlans(body.data || []);
  }

  async function loadSettings() {
    const body = await apiFetch('/settings');
    setSettings(body.data);
  }

  async function connected(firstTotal) {
    // Fetch the first page + orders before revealing the workspace so the KPI
    // strip never paints with zeroed "revenue / orders" numbers.
    setOffset(0);
    setTotal(firstTotal);
    await Promise.all([load(0, q, limit), loadOrders(0, orderFilter)]);
    setLoggedIn(true);
  }

  function cleared() {
    setLoggedIn(false);
    setRows([]);
    setTotal(0);
    setOrders([]);
    setOrderTotal(0);
    setStatusLine('Session dikunci & token dihapus');
    showToast('Session dikunci & token dihapus');
  }

  async function switchTab(next) {
    setTab(next);
    try {
      if (next === 'keys') await load();
      if (next === 'orders') await loadOrders(0, orderFilter);
      if (next === 'prices') await Promise.all([loadPlans(), loadSettings()]);
      if (next === 'settings') await loadSettings();
    } catch (err) {
      setStatusLine(err.message, 'err');
    }
  }

  // ── key actions ─────────────────────────────────────────────────────────
  async function onGenerate(payload) {
    const body = await apiFetch('/keys', { method: 'POST', body: payload });
    setOffset(0);
    const created = body.data?.keys || [];
    await load(0, q, limit);
    showToast(`${created.length} key baru dibuat · ${payload.note}`);
    return body;
  }

  async function onEditSave(key, payload) {
    await apiFetch('/keys/' + encodeURIComponent(key), { method: 'PATCH', body: payload });
    showToast('Key diperbarui: ' + key);
    await load();
  }

  async function onAction(action, k) {
    try {
      if (action === 'ban') {
        const verb = k.banned ? 'unrevoke' : 'revoke';
        await apiFetch('/keys/' + encodeURIComponent(k.key) + '/' + verb, { method: 'POST' });
        showToast((k.banned ? 'Key dipulihkan: ' : 'Key dibekukan: ') + k.key);
      } else if (action === 'reset') {
        if (!window.confirm('Reset HWID binding untuk ' + k.key + '?')) return;
        await apiFetch('/keys/' + encodeURIComponent(k.key) + '/reset-hwid', { method: 'POST' });
        showToast('HWID di-reset: ' + k.key);
      } else if (action === 'extend') {
        // Append one day to the current expiry (or start from now if none).
        const base = k.expires_at ? Math.max(Date.parse(k.expires_at), Date.now()) : Date.now();
        const days = Math.max(
          0.01,
          Math.round(((base + 86_400_000 - Date.now()) / 86_400_000) * 1000) / 1000
        );
        await apiFetch('/keys/' + encodeURIComponent(k.key), {
          method: 'PATCH',
          body: { duration_days: days },
        });
        showToast('Masa aktif +1 hari: ' + k.key);
      } else if (action === 'edit') {
        setEditing(k);
        return;
      } else if (action === 'delete') {
        if (!window.confirm('Hapus ' + k.key + ' permanen? Tidak bisa dikembalikan.')) return;
        await apiFetch('/keys/' + encodeURIComponent(k.key), { method: 'DELETE' });
        showToast('Key dihapus: ' + k.key);
        if (offset > 0 && offset >= total - 1) {
          setOffset(Math.max(0, offset - limit));
          await refresh(Math.max(0, offset - limit));
          return;
        }
      }
      await load();
    } catch (err) {
      setStatusLine(err.message, 'err');
    }
  }

  async function onCancelOrder(o) {
    if (!window.confirm('Batalkan order ' + o.order_id + '?')) return;
    try {
      const body = await apiFetch('/orders/' + encodeURIComponent(o.order_id), { method: 'DELETE' });
      showToast(
        body.data?.status === 'paid'
          ? 'Order sudah dibayar — key diterbitkan: ' + o.order_id
          : 'Order dibatalkan: ' + o.order_id,
      );
      await loadOrders(orderOffset, orderFilter);
    } catch (err) {
      setStatusLine(err.message, 'err');
    }
  }

  async function onSavePlan(id, payload) {
    const body = await apiFetch('/plans/' + id, { method: 'PATCH', body: payload });
    setPlans((list) => list.map((p) => (p.id === body.data.id ? body.data : p)));
    return body;
  }

  async function onSaveSettings(payload) {
    const body = await apiFetch('/settings', { method: 'PATCH', body: payload });
    setSettings(body.data);
    showToast('Settings disimpan');
    return body;
  }

  // ── paging / filtering ──────────────────────────────────────────────────
  function changeLimit(next) {
    setLimit(next);
    setOffset(0);
    refresh(0, q, next);
  }

  function prevPage() {
    const next = Math.max(0, offset - limit);
    setOffset(next);
    load(next);
  }

  function nextPage() {
    if (offset + limit < total) {
      const next = offset + limit;
      setOffset(next);
      load(next);
    }
  }

  function changeOrderFilter(next) {
    const apiStatus = next === 'ALL' ? '' : next;
    setOrderFilter(apiStatus);
    setOrderOffset(0);
    loadOrders(0, apiStatus).catch((err) => setStatusLine(err.message, 'err'));
  }

  function ordersPrev() {
    const next = Math.max(0, orderOffset - ORDER_PAGE);
    setOrderOffset(next);
    loadOrders(next).catch((err) => setStatusLine(err.message, 'err'));
  }

  function ordersNext() {
    if (orderOffset + ORDER_PAGE < orderTotal) {
      const next = orderOffset + ORDER_PAGE;
      setOrderOffset(next);
      loadOrders(next).catch((err) => setStatusLine(err.message, 'err'));
    }
  }

  // Auto-connect on first load when a token is already stored.
  const booted = useRef(false);
  useEffect(() => {
    if (booted.current) return;
    booted.current = true;
    if (!storedToken()) return;
    setTimeout(async () => {
      try {
        const probe = await apiFetch('/keys?limit=1');
        setTotal(probe.total || 0);
        await Promise.all([refresh(0, '', 50), loadOrders(0, '')]);
        setLoggedIn(true);
        setStatusLine(`Connected · ${probe.total || 0} key(s)`, 'ok');
      } catch (err) {
        setStatusLine(err.message, 'err');
      }
    }, 0);
    // Mount-only probe; the callbacks only touch stable setters.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  // Polling tick: keep the workspace live (30s) while a token is connected.
  useEffect(() => {
    if (!loggedIn) return;
    const t = setInterval(() => {
      load();
      loadOrders(0, orderFilter);
    }, 30_000);
    return () => clearInterval(t);
  }, [loggedIn, q, limit, orderFilter, load, loadOrders]);

  // Debounced search (matches the old 250ms behaviour).
  const searchTimer = useRef(0);
  function onSearch(value) {
    setQ(value);
    clearTimeout(searchTimer.current);
    searchTimer.current = setTimeout(() => {
      setOffset(0);
      load(0, value.trim(), limit);
    }, 250);
  }

  // ── derived view data ───────────────────────────────────────────────────
  const visibleKeys = rows.filter((k) => keyFilter === 'ALL' || keyState(k, now) === keyFilter);
  const keyStats = summarizeKeys(rows, now);
  const orderStats = summarizeOrders(orders);

  const counts = {
    keyCount: total,
    orderCount: orderTotal,
  };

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
              >
                <path d="M5 19V5l14 14V5" />
              </svg>
            </div>
            <div>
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
              onClick={() => refresh()}
              disabled={!loggedIn}
              title="Muat ulang data"
            >
              Refresh
            </button>
            <Link href="/" className="btn-ghost btn-compact">
              ← toko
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
            <KpiStrip keys={keyStats} orders={orderStats} orderCount={orderTotal} />

            <AdminTabs tab={tab} onChange={switchTab} counts={counts} />

            {tab === 'keys' && (
              <section className="admin-panel">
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
                      className="btn-accent"
                      onClick={() => setGenerateOpen(true)}
                    >
                      <svg
                        width="16"
                        height="16"
                        viewBox="0 0 24 24"
                        fill="none"
                        stroke="currentColor"
                        strokeWidth="2.4"
                      >
                        <path strokeLinecap="round" strokeLinejoin="round" d="M12 4v16m8-8H4" />
                      </svg>
                      Generate Keys
                    </button>
                  </div>
                </div>

                <KeysTable
                  rows={visibleKeys}
                  onAction={onAction}
                  onCopy={showToast}
                  canExtend
                  now={now}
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
              <section className="admin-panel">
                <div className="keys-toolbar">
                  <FilterPills
                    options={ORDER_FILTERS}
                    value={orderFilter || 'ALL'}
                    onChange={changeOrderFilter}
                    label="Filter status order"
                  />
                  <div className="tab-sync">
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
                  onRefresh={() => loadOrders().catch((err) => setStatusLine(err.message, 'err'))}
                  onPrev={ordersPrev}
                  onNext={ordersNext}
                />
              </section>
            )}

            {tab === 'prices' && (
              <section className="admin-panel">
                <PlansPanel
                  plans={plans}
                  onSave={onSavePlan}
                  settings={settings}
                  onSaveSettings={onSaveSettings}
                />
              </section>
            )}

            {tab === 'settings' && (
              <section className="admin-panel">
                <SettingsTab settings={settings} onSave={onSaveSettings} />
              </section>
            )}
          </div>
        )}

        <footer className="admin-footer">
          <span>noir license server · admin endpoints are protected by ADMIN_TOKEN</span>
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

      <Toast message={toast.message} kind={toast.kind} visible={toast.visible} />
    </div>
  );
}
