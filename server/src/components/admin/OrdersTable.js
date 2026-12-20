'use client';

import Pager from './Pager';
import StatusBadge from './StatusBadge';
import { fmtDateTime, rupiah } from '@/lib/format';

function methodChip(order) {
  if (order.provider === 'premku') {
    return {
      label: 'Premku · QRIS',
      className: 'method-chip premku',
      note: [order.premku_invoice, order.payment_total ? rupiah(order.payment_total) : '']
        .filter(Boolean)
        .join(' · '),
    };
  }
  return { label: 'QRIS (mock)', className: 'method-chip', note: '' };
}

/** Orders table. On phones each row becomes a stacked card (CSS + data-label). */
export default function OrdersTable({
  orders,
  total,
  offset,
  limit,
  onCancel,
  onRefresh,
  onPrev,
  onNext,
  busyOrder = '',
  loading = false,
}) {
  return (
    <div
      className={`surface-card orders-panel${loading ? ' is-refreshing' : ''}`}
      aria-busy={loading || undefined}
    >
      {loading && orders.length > 0 && <div className="table-loading-bar" aria-hidden="true" />}
      <div className="table-scroll">
        <table className="admin-table responsive-table">
          <caption className="sr-only">Daftar order</caption>
          <thead>
            <tr>
              <th>Order ID</th>
              <th>Plan &amp; Nominal</th>
              <th>Method</th>
              <th>Status</th>
              <th>Issued Key</th>
              <th>Timestamp</th>
              <th className="text-right">Action</th>
            </tr>
          </thead>
          <tbody>
            {loading && orders.length === 0 ? (
              <tr className="table-state-row">
                <td colSpan={7}>
                  <div className="admin-loading" role="status" aria-live="polite">
                    <span className="admin-loading-spinner" aria-hidden="true" />
                    <span>Memuat orders…</span>
                  </div>
                </td>
              </tr>
            ) : orders.length === 0 ? (
              <tr className="table-state-row">
                <td colSpan={7}>
                  <div className="table-empty">
                    <div className="table-empty-title">Belum ada order</div>
                    <p className="table-empty-copy">Order baru akan muncul di sini saat pembeli checkout.</p>
                  </div>
                </td>
              </tr>
            ) : (
              orders.map((o) => {
                const method = methodChip(o);
                const rowBusy = busyOrder === o.order_id;
                return (
                  <tr key={o.order_id} aria-busy={rowBusy || undefined}>
                    <td data-label="Order ID" className="mono order-id">
                      <div className="cell-main">{o.order_id}</div>
                    </td>
                    <td data-label="Plan">
                      <div className="cell-main">
                        <div className="order-plan">{o.plan_name || '-'}</div>
                        <div className="mono cell-dim">{rupiah(o.amount_idr)}</div>
                      </div>
                    </td>
                    <td data-label="Method">
                      <div className="cell-main">
                        <span className={method.className}>{method.label}</span>
                        {method.note && <div className="cell-note mono">{method.note}</div>}
                      </div>
                    </td>
                    <td data-label="Status">
                      <div className="cell-main">
                        <StatusBadge state={o.status.toUpperCase()} />
                      </div>
                    </td>
                    <td data-label="Issued Key" className="mono cell-dim">
                      <div className="cell-main key-code">{o.license_key || '—'}</div>
                    </td>
                    <td data-label="Timestamp" className="mono cell-muted">
                      <div className="cell-main">{fmtDateTime(o.paid_at || o.created_at)}</div>
                    </td>
                    <td data-label="Action" className="text-right">
                      <div className="cell-main action-cell">
                        {o.status === 'pending' ? (
                          <button
                            type="button"
                            className="btn-ghost btn-compact danger-text"
                            onClick={() => onCancel(o)}
                            disabled={rowBusy}
                            title="Batalkan order pending"
                          >
                            {rowBusy ? 'Memproses…' : 'Cancel'}
                          </button>
                        ) : (
                          <span className="cell-muted mono">Completed</span>
                        )}
                      </div>
                    </td>
                  </tr>
                );
              })
            )}
          </tbody>
        </table>
      </div>

      <div className="table-foot orders-foot">
        <button
          type="button"
          className="btn-ghost btn-compact"
          onClick={onRefresh}
          disabled={loading}
        >
          {loading ? 'Memuat…' : 'Refresh'}
        </button>
        <Pager total={total} offset={offset} limit={limit} onPrev={onPrev} onNext={onNext} />
      </div>
    </div>
  );
}
