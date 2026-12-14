// Wi-Fi Config: the network the device joins. The name is read from the
// phone's current Wi-Fi (location permission is required by the OS for that);
// the password is kept in memory for this setup only.
import NetInfo, { type NetInfoWifiState } from '@react-native-community/netinfo';
import * as Location from 'expo-location';
import { router, useLocalSearchParams } from 'expo-router';
import { useEffect, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { View } from 'react-native';

import { Button, Field, Notice, Screen, Text } from '../../components/ui';
import { utf8Length } from '../../lib/text';
import { usePairing } from '../../state/pairing';
import { space, useTheme } from '../../theme';

export default function WifiConfig() {
  const { c } = useTheme();
  const { t } = useTranslation();
  const { next } = useLocalSearchParams<{ next?: 'ez' | 'ap' }>();
  const existing = usePairing((s) => s.network);
  const setNetwork = usePairing((s) => s.setNetwork);
  const [ssid, setSsid] = useState(existing?.ssid ?? '');
  const [bssid, setBssid] = useState<string | undefined>(existing?.bssid);
  const [password, setPassword] = useState(existing?.password ?? '');
  const [perm, setPerm] = useState<boolean | null>(null);
  const [onWifi, setOnWifi] = useState(true);
  const [band5, setBand5] = useState(false);
  const [error, setError] = useState<string | null>(null);

  const readWifi = async () => {
    const state = await NetInfo.fetch('wifi');
    setOnWifi(state.type === 'wifi');
    if (state.type !== 'wifi') return;
    const d = (state as NetInfoWifiState).details;
    if (d.ssid && d.ssid !== '<unknown ssid>') {
      setSsid((cur) => cur || d.ssid!);
      setBssid(d.bssid ?? undefined);
    }
    setBand5(typeof d.frequency === 'number' && d.frequency > 4900);
  };

  useEffect(() => {
    void Location.getForegroundPermissionsAsync().then((p) => {
      setPerm(p.granted);
      void readWifi();
    });
  }, []);

  const askLocation = async () => {
    const p = await Location.requestForegroundPermissionsAsync();
    setPerm(p.granted);
    if (p.granted) await readWifi();
  };

  const submit = () => {
    const s = ssid; // SSIDs may contain leading or trailing spaces: kept exactly as typed
    if (!s || utf8Length(s) > 32) return setError(t('wifi.ssidRequired'));
    if (password.length > 0 && (password.length < 8 || utf8Length(password) > 64)) return setError(t('wifi.passwordShort'));
    setError(null);
    setNetwork({ ssid: s, bssid, password });
    router.push(next === 'ap' ? '/add/ap' : '/add/ez');
  };

  return (
    <Screen footer={<Button title={t('common.next')} onPress={submit} disabled={!ssid} />}>
      <Text variant="title">{t('wifi.title')}</Text>
      <Text variant="body" color={c.textMuted} style={{ marginTop: space.xs }}>
        {t('wifi.body')}
      </Text>
      <View style={{ gap: space.md, marginTop: space.xl }}>
        {!onWifi ? <Notice tone="warning" icon="wifi-outline" text={t('wifi.notWifi')} /> : null}
        {band5 ? <Notice tone="warning" icon="warning-outline" text={t('wifi.band5')} /> : null}
        {perm === false && !ssid ? (
          <View style={{ gap: space.sm }}>
            <Notice text={t('wifi.locationWhy')} icon="location-outline" />
            <Button title={t('wifi.allowLocation')} kind="secondary" icon="location-outline" onPress={() => void askLocation()} />
          </View>
        ) : null}
        <Field label={t('wifi.ssid')} value={ssid} onChangeText={(v) => { setSsid(v); setBssid(undefined); }} autoCapitalize="none" autoCorrect={false} />
        <Field label={t('wifi.password')} value={password} onChangeText={setPassword} secure autoCapitalize="none" autoCorrect={false} textContentType="password" error={error} hint={t('wifi.passwordNote')} />
      </View>
    </Screen>
  );
}
