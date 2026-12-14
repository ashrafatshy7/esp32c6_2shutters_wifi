import { useColorScheme } from 'react-native';

import { useApp } from '../state/store';

export type Palette = {
  bg: string;
  surface: string;
  surfaceAlt: string;
  border: string;
  text: string;
  textMuted: string;
  textFaint: string;
  accent: string;
  accentSoft: string;
  onAccent: string;
  success: string;
  warning: string;
  danger: string;
  dangerSoft: string;
  shutterSlat: string;
  shutterSky: string;
  overlay: string;
};

const light: Palette = {
  bg: '#F4F3EF',
  surface: '#FFFFFF',
  surfaceAlt: '#ECEAE4',
  border: '#E2DFD8',
  text: '#16181B',
  textMuted: '#5F636A',
  textFaint: '#9A9DA3',
  accent: '#D9772B',
  accentSoft: '#FBE9D9',
  onAccent: '#FFFFFF',
  success: '#2E9D62',
  warning: '#C98A12',
  danger: '#D2453B',
  dangerSoft: '#FBE3E1',
  shutterSlat: '#C9C4B8',
  shutterSky: '#CFE3F4',
  overlay: 'rgba(16,18,20,0.45)',
};

const dark: Palette = {
  bg: '#0E0F11',
  surface: '#17191C',
  surfaceAlt: '#212428',
  border: '#2A2D32',
  text: '#F2F1EE',
  textMuted: '#A3A6AC',
  textFaint: '#6C7076',
  accent: '#F0924A',
  accentSoft: '#3A2717',
  onAccent: '#1A1008',
  success: '#4CC384',
  warning: '#E5A93A',
  danger: '#F0645A',
  dangerSoft: '#3B1D1B',
  shutterSlat: '#4A4D52',
  shutterSky: '#1E3346',
  overlay: 'rgba(0,0,0,0.6)',
};

export const space = { xs: 4, sm: 8, md: 12, lg: 16, xl: 24, xxl: 32 } as const;
export const radius = { sm: 10, md: 14, lg: 20, xl: 28, pill: 999 } as const;

export const type = {
  display: { fontSize: 32, fontWeight: '700' as const, letterSpacing: -0.6 },
  title: { fontSize: 24, fontWeight: '700' as const, letterSpacing: -0.3 },
  heading: { fontSize: 18, fontWeight: '600' as const, letterSpacing: -0.2 },
  body: { fontSize: 16, fontWeight: '400' as const },
  bodyStrong: { fontSize: 16, fontWeight: '600' as const },
  caption: { fontSize: 13, fontWeight: '500' as const },
  overline: { fontSize: 12, fontWeight: '600' as const, letterSpacing: 0.6, textTransform: 'uppercase' as const },
};

export type Theme = { dark: boolean; c: Palette };

export function useTheme(): Theme {
  const system = useColorScheme();
  const pref = useApp((s) => s.settings.theme);
  const isDark = pref === 'system' ? system === 'dark' : pref === 'dark';
  return { dark: isDark, c: isDark ? dark : light };
}

export const palettes = { light, dark };
