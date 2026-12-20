// Central SEO constants. The canonical origin points at the production domain
// so preview deployments and the legacy *.vercel.app host do not compete with
// it in search results. Override with NEXT_PUBLIC_SITE_URL when needed.
export const SITE_URL = (
  process.env.NEXT_PUBLIC_SITE_URL || 'https://noirwtf.vercel.app'
).replace(/\/+$/, '');

export const SITE_NAME = 'noir';

export const SITE_TITLE = 'noir — Mod Menu Roblox, ESP, Aimbot & License Store';

export const SITE_DESCRIPTION =
  'noir adalah mod menu Roblox PC dengan ESP, aimbot, movement, dan update otomatis. Bayar QRIS, key langsung terbit otomatis, tersedia trial gratis.';

export const SITE_KEYWORDS = [
  'noir',
  'noir mod menu',
  'mod menu Roblox',
  'mod menu Roblox PC',
  'script Roblox',
  'executor Roblox',
  'ESP Roblox',
  'aimbot Roblox',
  'silent aim',
  'movement Roblox',
  'serial key Roblox',
  'license store',
  'toko lisensi',
  'QRIS',
  'noirwtf',
];
