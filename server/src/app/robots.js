import { SITE_URL } from '@/lib/seo';

export default function robots() {
  return {
    rules: [
      {
        userAgent: '*',
        allow: '/',
        // Keep private/transactional routes out of the index. Meta robots tags
        // are also set on /admin and /pay as defense in depth.
        disallow: ['/api/', '/admin', '/pay', '/health'],
      },
    ],
    sitemap: `${SITE_URL}/sitemap.xml`,
    host: SITE_URL,
  };
}
