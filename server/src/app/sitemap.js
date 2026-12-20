import { cacheLife } from 'next/cache';
import { SITE_URL } from '@/lib/seo';

export default async function sitemap() {
  'use cache';
  cacheLife('days');

  const lastModified = new Date();

  return [
    {
      url: `${SITE_URL}/`,
      lastModified,
      changeFrequency: 'daily',
      priority: 1,
    },
    {
      url: `${SITE_URL}/download`,
      lastModified,
      changeFrequency: 'weekly',
      priority: 0.6,
    },
  ];
}
