'use client';

import { fmt, keyStatus } from './key-utils';

/** Single key row. Actions are lifted to the parent via onAction. */
export default function KeyRow({ k, onAction }) {
  const st = keyStatus(k);

  return (
    <tr>
      <td className="mono">{k.key}</td>
      <td>
        <span className={'badge ' + st.cls}>{st.label}</span>
      </td>
      <td className="mono dim">{k.hwid ? k.hwid : '—'}</td>
      <td className="dim">{k.note || ''}</td>
      <td className="dim">{k.expires_at ? fmt(k.expires_at) : 'lifetime'}</td>
      <td className="dim">{k.last_seen_at ? fmt(k.last_seen_at) : '—'}</td>
      <td className="actions">
        <button type="button" className="small" onClick={() => onAction('ban', k)}>
          {k.banned ? 'Unrevoke' : 'Revoke'}
        </button>
        <button type="button" className="small" onClick={() => onAction('reset', k)} disabled={!k.hwid}>
          Reset HWID
        </button>
        <button type="button" className="small" onClick={() => onAction('edit', k)}>
          Edit
        </button>
        <button type="button" className="small danger" onClick={() => onAction('delete', k)}>
          Delete
        </button>
      </td>
    </tr>
  );
}
