import { adminRoute } from '@/lib/admin-route';
import { getSettings, setSettings, validateSettingsPatch } from '@/lib/settings';
import { preflightNoCors, withErrors } from '@/lib/http';

export const OPTIONS = withErrors(preflightNoCors, { cors: false });

// GET /api/v1/admin/settings
export const GET = adminRoute(async () => ({
  status: 200,
  body: { success: true, data: await getSettings() },
}));

// PATCH /api/v1/admin/settings  { trial_hours?, download_file?, store_name?, store_tagline? }
export const PATCH = adminRoute(
  async (body) => {
    const check = validateSettingsPatch(body);
    if (!check.ok) {
      const message = Object.values(check.errors)[0] || 'Invalid settings';
      return {
        status: 400,
        body: { success: false, code: 'invalid_settings', message, errors: check.errors },
      };
    }
    if (!Object.keys(check.updates).length) {
      return {
        status: 400,
        body: {
          success: false,
          code: 'nothing_to_update',
          message: 'Provide trial_hours, download_file, store_name or store_tagline',
        },
      };
    }
    await setSettings(check.updates);
    return { status: 200, body: { success: true, data: await getSettings() } };
  },
  { method: 'PATCH' },
);
