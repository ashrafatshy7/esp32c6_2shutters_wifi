import NetInfo from '@react-native-community/netinfo';
import { reloadAppAsync } from 'expo';
import { DarkTheme, DefaultTheme, Stack, ThemeProvider } from 'expo-router';
import * as SplashScreen from 'expo-splash-screen';
import { StatusBar } from 'expo-status-bar';
import * as SystemUI from 'expo-system-ui';
import { useEffect, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { SafeAreaProvider } from 'react-native-safe-area-context';

import { applyDirection, initI18n } from '../i18n';
import { deviceManager } from '../lib/net/manager';
import { useApp } from '../state/store';
import { useTheme } from '../theme';

void SplashScreen.preventAutoHideAsync().catch(() => undefined);
// iOS needs this to report the Wi-Fi name (with location permission granted).
NetInfo.configure({ shouldFetchWiFiSSID: true });

function useHydrated() {
  const [done, setDone] = useState(useApp.persist.hasHydrated());
  useEffect(() => {
    if (done) return;
    const unsub = useApp.persist.onFinishHydration(() => setDone(true));
    if (useApp.persist.hasHydrated()) setDone(true);
    return unsub;
  }, [done]);
  return done;
}

export default function RootLayout() {
  const hydrated = useHydrated();
  const language = useApp((s) => s.settings.language);
  const [ready, setReady] = useState(false);

  useEffect(() => {
    if (!hydrated) return;
    const lang = initI18n(language);
    let cancelled = false;
    void applyDirection(lang).then((reload) => {
      if (cancelled) return;
      // Text direction is fixed at start-up: restart once to apply it.
      if (reload) void reloadAppAsync('layout direction changed');
      else setReady(true);
    });
    return () => {
      cancelled = true;
    };
  }, [hydrated, language]);

  useEffect(() => {
    if (!ready) return;
    deviceManager.start();
    void SplashScreen.hideAsync().catch(() => undefined);
  }, [ready]);

  if (!ready) return null;
  return (
    <SafeAreaProvider>
      <Navigation />
    </SafeAreaProvider>
  );
}

function Navigation() {
  const { c, dark } = useTheme();
  const { t } = useTranslation();
  useEffect(() => {
    void SystemUI.setBackgroundColorAsync(c.bg);
  }, [c.bg]);
  const navTheme = {
    ...(dark ? DarkTheme : DefaultTheme),
    colors: { ...(dark ? DarkTheme : DefaultTheme).colors, primary: c.accent, background: c.bg, card: c.bg, text: c.text, border: c.border },
  };
  return (
    <ThemeProvider value={navTheme}>
      <StatusBar style={dark ? 'light' : 'dark'} />
      <Stack
        screenOptions={{
          headerShadowVisible: false,
          headerStyle: { backgroundColor: c.bg },
          headerTintColor: c.text,
          headerBackButtonDisplayMode: 'minimal',
          contentStyle: { backgroundColor: c.bg },
        }}>
        <Stack.Screen name="(tabs)" options={{ headerShown: false }} />
        <Stack.Screen name="add/index" options={{ title: t('add.title'), presentation: 'modal' }} />
        <Stack.Screen name="add/discover" options={{ title: t('discovery.title') }} />
        <Stack.Screen name="add/wifi" options={{ title: t('wifi.title') }} />
        <Stack.Screen name="add/ez" options={{ title: t('ez.title') }} />
        <Stack.Screen name="add/ap" options={{ title: t('ap.title') }} />
        <Stack.Screen name="add/progress" options={{ title: t('progress.title'), gestureEnabled: false, headerBackVisible: false }} />
        <Stack.Screen name="add/done" options={{ title: t('added.title'), gestureEnabled: false, headerBackVisible: false }} />
        <Stack.Screen name="device/[id]/index" options={{ title: '' }} />
        <Stack.Screen name="device/[id]/shutter/[ch]" options={{ title: '' }} />
        <Stack.Screen name="device/[id]/settings" options={{ title: t('deviceSettings.title') }} />
        <Stack.Screen name="remote" options={{ title: t('remote.title') }} />
      </Stack>
    </ThemeProvider>
  );
}
