// i18n: English, Hebrew and Arabic. Hebrew and Arabic are right-to-left; the
// layout direction is set natively (I18nManager) and needs one app restart
// when it changes, which the settings screen does for the user.
import AsyncStorage from '@react-native-async-storage/async-storage';
import { getLocales } from 'expo-localization';
import i18next from 'i18next';
import { initReactI18next } from 'react-i18next';
import { I18nManager } from 'react-native';

import ar from './ar';
import en from './en';
import he from './he';
import type { LanguagePref } from '../state/store';

export type Lang = 'en' | 'he' | 'ar';
export const LANGS: Lang[] = ['en', 'he', 'ar'];
export const LANG_NAMES: Record<Lang, string> = { en: 'English', he: 'עברית', ar: 'العربية' };

export const isRtlLang = (l: Lang) => l === 'he' || l === 'ar';

export function resolveLang(pref: LanguagePref): Lang {
  if (pref !== 'system') return pref;
  for (const loc of getLocales()) {
    const code = (loc.languageCode ?? '').toLowerCase();
    if (code === 'he' || code === 'iw') return 'he';
    if (code === 'ar') return 'ar';
    if (code === 'en') return 'en';
  }
  return 'en';
}

export function initI18n(pref: LanguagePref) {
  const lng = resolveLang(pref);
  if (!i18next.isInitialized) {
    void i18next.use(initReactI18next).init({
      resources: { en: { translation: en }, he: { translation: he }, ar: { translation: ar } },
      lng,
      fallbackLng: 'en',
      interpolation: { escapeValue: false },
      returnNull: false,
    });
  } else if (i18next.language !== lng) {
    void i18next.changeLanguage(lng);
  }
  return lng;
}

const RELOAD_KEY = 'rtl-reload-for';

// Sets the native layout direction for the language. Resolves true when a
// restart is needed to apply it. Restarts at most once per change: if the
// direction still differs after that restart, the app goes on as it is.
export async function applyDirection(lang: Lang): Promise<boolean> {
  const rtl = isRtlLang(lang);
  I18nManager.allowRTL(true);
  if (I18nManager.isRTL === rtl) {
    await AsyncStorage.removeItem(RELOAD_KEY).catch(() => undefined);
    return false;
  }
  I18nManager.forceRTL(rtl);
  const tried = await AsyncStorage.getItem(RELOAD_KEY).catch(() => null);
  if (tried === String(rtl)) return false;
  await AsyncStorage.setItem(RELOAD_KEY, String(rtl)).catch(() => undefined);
  return true;
}

export default i18next;
