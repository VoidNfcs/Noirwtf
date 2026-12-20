import { randomBytes } from 'node:crypto';
import { KEY_PREFIX } from './config.js';

// Ambiguous characters (0/O, 1/I) are removed so keys are easy to read/type.
const ALPHABET = 'ABCDEFGHJKLMNPQRSTUVWXYZ23456789';
const GROUP = 4;
const GROUPS = 2;

/**
 * Uppercase and strip spaces so "noir-4f7a 9c21" matches "NOIR-4F7A-9C21".
 * Must mirror normalize_key() in the C++ client.
 */
export function normalizeKey(value) {
  return String(value ?? '')
    .toUpperCase()
    .replace(/[\s\t\r\n]/g, '');
}

export function keyPattern(prefix = KEY_PREFIX) {
  return new RegExp(`^${prefix}-[A-Z0-9]{${GROUP}}-[A-Z0-9]{${GROUP}}$`);
}

export function isValidKeyFormat(key, prefix = KEY_PREFIX) {
  return keyPattern(prefix).test(key);
}

function randomGroup() {
  const bytes = randomBytes(GROUP);
  let out = '';
  for (let i = 0; i < GROUP; i++) out += ALPHABET[bytes[i] % ALPHABET.length];
  return out;
}

/** Generates a key like NOIR-7K3M-Q9XZ. */
export function generateKey(prefix = KEY_PREFIX) {
  const groups = [];
  for (let i = 0; i < GROUPS; i++) groups.push(randomGroup());
  return `${prefix}-${groups.join('-')}`;
}

/** Lowercase hex-ish HWID: allow 8..128 chars of [A-Za-z0-9_-]. */
export function isValidHwid(hwid) {
  return /^[A-Za-z0-9_-]{8,128}$/.test(hwid);
}
