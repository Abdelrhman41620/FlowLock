// The one place the settings commands are sent from, and the one place their
// answers are turned into a sentence a person can read.
//
// Every command here writes the same config the app's own window writes, and
// every screen shows the value that comes back in the next frame. Nothing on a
// page flips itself: a switch that the engine did not take keeps reading as it
// was, with a line saying why.

import { sendCommand } from './host-bridge';

export type SettingResult = { ok: boolean; error?: string };

export async function runSetting(cmd: string, extra?: Record<string, unknown>, timeoutMs = 4000): Promise<SettingResult> {
  const ack = await sendCommand(cmd, timeoutMs, extra);
  return { ok: ack.ok, error: ack.error };
}

// What to say when a command did not land. The three cases are different
// failures and a person should not have to guess which one happened.
export function settingNote(r: SettingResult, ar: boolean): string | null {
  if (r.ok) return null;
  if (r.error === 'timeout') return ar ? 'لا رد من المحرك' : 'No answer from the engine';
  if (r.error === 'no-host') return ar ? 'هذه النافذة غير موصولة بالمحرك' : 'This window is not attached to the engine';
  if (r.error === 'the engine did not take it') return ar ? 'المحرك رفض الأمر' : 'The engine refused it';
  return ar ? 'المحرك لم يأخذ الأمر' : 'The engine did not take it';
}

// KB/s the way the app's own window writes it.
export function kbText(kb: number, ar: boolean): string {
  if (!Number.isFinite(kb) || kb <= 0) return ar ? 'بلا حد' : 'no limit';
  return kb >= 1024 ? `${(kb / 1024).toFixed(1)} MB/s` : `${Math.round(kb)} KB/s`;
}

// A byte count, in the units the Limits page already uses.
export function bytesText(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes <= 0) return '0';
  if (bytes >= 1e9) return `${(bytes / 1e9).toFixed(1)} GB`;
  if (bytes >= 1e6) return `${(bytes / 1e6).toFixed(0)} MB`;
  return `${Math.max(1, Math.round(bytes / 1e3))} KB`;
}

export const PRIORITY_NAMES = {
  en: ['Critical', 'High', 'Normal', 'Low'],
  ar: ['حرج', 'عالي', 'عادي', 'منخفض'],
};

export const QUOTA_ACTIONS = {
  en: ['Notify', 'Throttle', 'Block'],
  ar: ['تنبيه', 'تقييد', 'حجب'],
};

export const QUOTA_PERIODS = {
  en: ['Daily', 'Weekly', 'Monthly'],
  ar: ['يومي', 'أسبوعي', 'شهري'],
};

// The OSD's seven readings, in the bit order the engine uses.
export const OSD_READINGS = {
  en: ['FPS', 'Temp', 'RAM', 'Ping', 'Net', 'CPU', 'GPU'],
  ar: ['إطارات', 'حرارة', 'رام', 'بينغ', 'شبكة', 'معالج', 'كرت'],
};

export const OSD_CORNERS = {
  en: ['Top left', 'Top right', 'Bottom left', 'Bottom right'],
  ar: ['أعلى يسار', 'أعلى يمين', 'أسفل يسار', 'أسفل يمين'],
};
