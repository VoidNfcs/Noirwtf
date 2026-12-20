'use client';

import Pager from './Pager';
import StatusBadge from './StatusBadge';
import { fmtDateTime, rupiah } from '@/lib/format';

function methodChip(order) {
  if (order.provider === 'premku') {
    return {
      label: 'Premku · QRIS',
      className: 'method-chip premku',
      note: [
        order.premku_invoice,
        order.payment_total ? rupiah(order.payment_total) : '',
      ]
        .filter(Boolean)
        .join(' · '),
    };
  }
  return { label: 'QRIS (mock)', className: 'method-chip', note: '' };
}

/** Orders table in the mockup style. Only pending orders can be canceled. */
export default function OrdersTable({ orders, total, offset, limit, onCancel, onRefresh, onPrev, onNext }) {
  return (
    <div className="surface-card orders-panel">
      <div className="table-scroll">
        <table className="admin-table">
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
            {orders.length === 0 ? (
              <tr>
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
                return (
                  <tr key={o.order_id}>
                    <td className="mono order-id">{o.order_id}</td>
                    <td>
                      <div className="order-plan">{o.plan_name || '-'}</div>
                      <div className="mono cell-dim">{rupiah(o.amount_idr)}</div>
                    </td>
                    <td>
                      <span className={method.className}>{method.label}</span>
                      {method.note && <div className="cell-note mono">{method.note}</div>}
                    </td>
                    <td>
                      <StatusBadge state={o.status.toUpperCase()} />
                    </td>
                    <td className="mono cell-dim">{o.license_key || '—'}</td>
                    <td className="mono cell-muted">{fmtDateTime(o.paid_at || o.created_at)}</td>
                    <td className="text-right">
                      {o.status === 'pending' ? (
                        <button
                          type="button"
                          className="btn-ghost btn-compact danger-text"
                          onClick={() => onCancel(o)}
                          title="Batalkan order pending"
                        >
                          Cancel
                        </button>
                      ) : (
                        <span className="cell-muted mono">Completed</span>
                      )}
                    </td>
                  </tr>
                );
              })
            )}
          </tbody>
        </table>
      </div>

      <div className="table-foot">
        <button type="button" className="btn-ghost btn-compact" onClick={onRefresh}>
          Refresh
        </button>
        <Pager total={total} offset={offset} limit={limit} onPrev={onPrev} onNext={onNext} />
      </div>
    </div>
  );
}
