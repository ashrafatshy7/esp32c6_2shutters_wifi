// Discovery: devices on the phone's network (mDNS + subnet fallback), each
// confirmed through its /api/v1/info answer.
import { MaterialCommunityIcons } from '@expo/vector-icons';
import { router } from 'expo-router';
import { useCallback, useEffect, useRef, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { ActivityIndicator, View } from 'react-native';
import Animated, { FadeInDown } from 'react-native-reanimated';

import { Button, Card, Chevron, EmptyState, Notice, Pill, Screen, Section, Text } from '../../components/ui';
import { discoverAll, type Found } from '../../lib/discovery/discovery';
import { useApp } from '../../state/store';
import { radius, space, useTheme } from '../../theme';

export default function Discovery() {
  const { c } = useTheme();
  const { t } = useTranslation();
  const devices = useApp((s) => s.devices);
  const [found, setFound] = useState<Found[]>([]);
  const [busy, setBusy] = useState(false);
  const abort = useRef<AbortController | null>(null);

  const run = useCallback(() => {
    abort.current?.abort();
    const ac = new AbortController();
    abort.current = ac;
    setFound([]);
    setBusy(true);
    discoverAll((f) => setFound((prev) => [...prev.filter((p) => p.info.deviceId !== f.info.deviceId), f]), { signal: ac.signal, timeoutMs: 8000 })
      .catch(() => undefined)
      .finally(() => !ac.signal.aborted && setBusy(false));
  }, []);

  useEffect(() => {
    run();
    return () => abort.current?.abort();
  }, [run]);

  const open = (f: Found) => router.push({ pathname: '/add', params: { id: f.info.deviceId, host: f.host } });

  return (
    <Screen>
      {busy ? (
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: space.sm, marginTop: space.sm }}>
          <ActivityIndicator color={c.accent} />
          <Text variant="body" color={c.textMuted}>
            {t('discovery.searching')}
          </Text>
        </View>
      ) : null}
      {!busy && found.length === 0 ? <EmptyState icon="wifi-strength-off-outline" title={t('discovery.none')} body={t('discovery.noneHint')} /> : null}
      {found.length > 0 ? (
        <Section>
          {found.map((f, i) => {
            const mine = !!devices[f.info.deviceId];
            const open_ = !f.info.claimed || f.info.pairing;
            return (
              <Animated.View key={f.info.deviceId} entering={FadeInDown.delay(i * 40).springify()}>
                <Card onPress={mine ? () => router.push(`/device/${f.info.deviceId}`) : open_ ? () => open(f) : undefined}>
                  <View style={{ flexDirection: 'row', alignItems: 'center', gap: space.md }}>
                    <View style={{ width: 44, height: 44, borderRadius: radius.md, backgroundColor: c.accentSoft, alignItems: 'center', justifyContent: 'center' }}>
                      <MaterialCommunityIcons name="blinds" size={24} color={c.accent} />
                    </View>
                    <View style={{ flex: 1, gap: 4 }}>
                      <Text variant="bodyStrong" numberOfLines={1}>
                        {f.info.name || f.info.deviceId}
                      </Text>
                      <Text variant="caption" color={c.textMuted}>
                        {f.info.deviceId} · {f.host}
                      </Text>
                      <Pill
                        text={mine ? t('discovery.alreadyYours') : open_ ? t('discovery.available') : t('discovery.ownedElsewhere')}
                        tone={mine ? 'success' : open_ ? 'accent' : 'default'}
                      />
                    </View>
                    {mine || open_ ? <Chevron /> : null}
                  </View>
                  {!mine && !open_ ? <View style={{ marginTop: space.md }}><Notice text={t('discovery.ownedHint')} /></View> : null}
                </Card>
              </Animated.View>
            );
          })}
          {found.some((f) => !devices[f.info.deviceId] && (!f.info.claimed || f.info.pairing)) ? <Notice text={t('discovery.needCode')} /> : null}
        </Section>
      ) : null}
      <View style={{ marginTop: space.xl }}>
        <Button title={t('discovery.scanAgain')} kind="secondary" icon="refresh" onPress={run} disabled={busy} />
      </View>
    </Screen>
  );
}
