// Rendered by app/[...slug]/page.js (notFound()) and by API routes that
// call notFound(). Returns JSON so unknown paths stay machine-readable.
export default function NotFound() {
  return (
    <pre style={{ padding: 20, fontFamily: 'monospace' }}>
      {JSON.stringify({ success: false, code: 'not_found', message: 'No route for this path' })}
    </pre>
  );
}
