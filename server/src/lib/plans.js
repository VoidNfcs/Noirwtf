import { query } from './db.js';

const LIMITS = {
  nameMax: 60,
  priceMax: 100_000_000,
  durationMaxDays: 36_500,
};

function badRequest(code, message) {
  return { status: 400, body: { success: false, code, message } };
}

export function mapPlan(row) {
  if (!row) return null;
  return {
    id: row.id,
    code: row.code,
    name: row.name,
    price_idr: row.price_idr,
    duration_days: row.duration_days,
    minutes: row.minutes ?? null,
    active: !!row.active,
    sort: row.sort,
  };
}

/** Human duration label: prefers `minutes` for short plans, else days. */
export function planLabel(plan) {
  if (!plan) return '';
  if (plan.minutes) {
    const m = Number(plan.minutes);
    if (m % 60 === 0) return m === 60 ? '1 jam' : `${m / 60} jam`;
    return `${m} menit`;
  }
  const d = Number(plan.duration_days);
  if (d === 1) return '1 hari';
  if (d === 7) return '1 minggu';
  if (d === 30) return '1 bulan';
  return `${d} hari`;
}

export async function listActivePlans() {
  const result = await query('SELECT * FROM plans WHERE active = 1 ORDER BY sort, id');
  return result.rows.map(mapPlan);
}

export async function listAllPlans() {
  const result = await query('SELECT * FROM plans ORDER BY sort, id');
  return result.rows.map(mapPlan);
}

export async function findPlan(id) {
  const planId = Number(id);
  if (!Number.isInteger(planId) || planId <= 0) return null;
  const result = await query('SELECT * FROM plans WHERE id = $1', [planId]);
  return mapPlan(result.rows[0]);
}

export async function findPlanByCode(code) {
  const result = await query('SELECT * FROM plans WHERE code = $1', [code]);
  return mapPlan(result.rows[0]);
}

/** PATCH semantics: only fields present in `body` are written. */
export async function updatePlan(id, body) {
  const current = await findPlan(id);
  if (!current) return { status: 404, body: { success: false, code: 'not_found', message: 'Plan not found' } };

  const fields = [];
  const values = [];
  let clearMinutes = false;

  if (body.name !== undefined) {
    const name = typeof body.name === 'string' ? body.name.trim().replace(/\s+/g, ' ') : '';
    if (!name) return badRequest('bad_name', 'name must be a non-empty string');
    if (name.length > LIMITS.nameMax) {
      return badRequest('bad_name', `name must be at most ${LIMITS.nameMax} characters`);
    }
    fields.push(`name = $${values.length + 1}`);
    values.push(name);
  }

  if (body.price_idr !== undefined) {
    const price = Number(body.price_idr);
    if (!Number.isInteger(price) || price < 0 || price > LIMITS.priceMax) {
      return badRequest(
        'bad_price',
        `price_idr must be an integer between 0 and ${LIMITS.priceMax}`,
      );
    }
    fields.push(`price_idr = $${values.length + 1}`);
    values.push(price);
  }

  if (body.duration_days !== undefined) {
    const days = Number(body.duration_days);
    if (!Number.isFinite(days) || days <= 0 || days > LIMITS.durationMaxDays) {
      return badRequest(
        'bad_duration',
        `duration_days must be a positive number up to ${LIMITS.durationMaxDays}`,
      );
    }
    fields.push(`duration_days = $${values.length + 1}`);
    values.push(days);
    clearMinutes = true;
  }

  if (body.minutes !== undefined) {
    if (body.duration_days !== undefined) {
      return badRequest('bad_duration', 'Send either duration_days or minutes, not both');
    }
    if (body.minutes === null || body.minutes === '') {
      clearMinutes = true;
    } else {
      const minutes = Number(body.minutes);
      if (!Number.isInteger(minutes) || minutes <= 0 || minutes > LIMITS.durationMaxDays * 1440) {
        return badRequest('bad_minutes', 'minutes must be a positive integer or null');
      }
      fields.push(`minutes = $${values.length + 1}`, `duration_days = $${values.length + 2}`);
      values.push(minutes, minutes / 1440);
    }
  }

  // Switching to days / clearing minutes removes a previous minute duration.
  if (clearMinutes) fields.push('minutes = NULL');

  if (body.active !== undefined) {
    if (typeof body.active !== 'boolean') {
      return badRequest('bad_active', 'active must be a boolean');
    }
    if (!body.active && current.active) {
      const others = await query('SELECT COUNT(*) AS c FROM plans WHERE active = 1 AND id <> $1', [
        current.id,
      ]);
      if (Number(others.rows[0].c) === 0) {
        return badRequest('last_active_plan', 'At least one plan must stay active');
      }
    }
    fields.push(`active = $${values.length + 1}`);
    values.push(body.active ? 1 : 0);
  }

  if (body.sort !== undefined) {
    const sort = Number(body.sort);
    if (!Number.isInteger(sort) || Math.abs(sort) > 1_000_000) {
      return badRequest('bad_sort', 'sort must be an integer');
    }
    fields.push(`sort = $${values.length + 1}`);
    values.push(sort);
  }

  if (!fields.length) {
    return {
      status: 400,
      body: {
        success: false,
        code: 'nothing_to_update',
        message: 'Provide name, price_idr, duration_days, minutes, active or sort',
      },
    };
  }

  await query(`UPDATE plans SET ${fields.join(', ')} WHERE id = $${values.length + 1}`, [...values, current.id]);
  return { status: 200, body: { success: true, data: await findPlan(current.id) } };
}
