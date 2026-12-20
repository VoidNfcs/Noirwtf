import { adminRoute } from '@/lib/admin-route';
import { getSettings, setSettings } from '@/lib/settings';
import { preflight, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflight);

// GET /api/v1/admin/settings
export const GET = adminRoute(async () => ({ status: 200, body: { success: true, data: await getSettings() } }));

// PATCH /api/v1/admin/settings  { trial_hours?, download_file?, store_name?, store_tagline? }
export const PATCH = adminRoute(
  async (body) => {
    await setSettings(body);
    return { status: 200, body: { success: true, data: await getSettings() } };
  },
  { method: 'PATCH' },
);
