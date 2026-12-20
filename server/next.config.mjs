/** @type {import('next').NextConfig} */
const ADMIN_SECURITY_HEADERS = [
  { key: 'Cache-Control', value: 'no-store, max-age=0' },
  { key: 'X-Robots-Tag', value: 'noindex, nofollow, noarchive' },
  { key: 'X-Frame-Options', value: 'DENY' },
  { key: 'X-Content-Type-Options', value: 'nosniff' },
  { key: 'Referrer-Policy', value: 'no-referrer' },
];

const nextConfig = {
  cacheComponents: true,
  partialPrefetching: true,
  poweredByHeader: false,
  serverExternalPackages: ['pg'],
  // Playwright / manual checks hit the dev server on 127.0.0.1 as well as
  // localhost; without this Next.js blocks the dev-only HMR/asset requests
  // from the other host name.
  allowedDevOrigins: ['127.0.0.1'],
  turbopack: {
    rules: {
      '*.css': {
        loaders: ['@tailwindcss/turbopack'],
        as: '*.css',
      },
    },
  },
  // The admin dashboard and its API are private surfaces: never cache them,
  // never let them be framed, and keep them out of search indexes at the HTTP
  // level as well as via the noindex metadata.
  async headers() {
    return [
      { source: '/admin', headers: ADMIN_SECURITY_HEADERS },
      { source: '/api/v1/admin/:path*', headers: ADMIN_SECURITY_HEADERS },
    ];
  },
};

export default nextConfig;
