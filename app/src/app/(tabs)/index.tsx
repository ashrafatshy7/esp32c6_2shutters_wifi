// Home: greeting, connection summary, whole-home group control, favorites and rooms.
import { Ionicons } from '@expo/vector-icons';
import { router } from 'expo-router';
import { useMemo } from 'react';
import { useTranslation } from 'react-i18next';
import { Pressable, View } from 'react-native';
import Animated, { FadeInDown } from 'react-native-reanimated';
import { useSafeAreaInsets } from 'react-native-safe-area-context';
import { useShallow } from 'zustand/react/shallow';

import { GroupBar, ShutterCard } from '../../components/shutter';
import { Button, Card, DEVICE_ICONS, EmptyState, Screen, Section, Text } from '../../components/ui';
import { haptic } from '../../lib/haptics';
import { deviceList, useApp } from '../../state/store';
import { radius, space, useTheme } from '../../theme';
import { MaterialCommunityIcons } from '@expo/vector-icons';

export default function Home() {
  const { c } = useTheme();
  const { t } = useTranslation();
  const insets = useSafeAreaInsets();
  const devices = useApp(useShallow(deviceList));
  const rooms = useApp((s) => s.rooms);
  const status = useApp((s) => s.status);
  const live = useApp((s) => s.live);

  const online = devices.filter((d) => status[d.deviceId] === 'online').length;
  const hour = new Date().getHours();
  const greeting = hour < 12 ? t('home.greetingMorning') : hour < 18 ? t('home.greetingAfternoon') : t('home.greetingEvening');
  const favorites = useMemo(() => devices.filter((d) => d.favorite), [devices]);

  return (
    <Screen>
      <View style={{ paddingTop: insets.top + space.md, flexDirection: 'row', alignItems: 'flex-start', justifyContent: 'space-between' }}>
        <View style={{ flex: 1, gap: 4 }}>
          <Text variant="display">{greeting}</Text>
          {devices.length > 0 ? (
            <Text variant="body" color={c.textMuted}>
              {t('home.devicesOnline', { online, total: devices.length })}
            </Text>
          ) : null}
        </View>
        <Pressable
          accessibilityRole="button"
          accessibilityLabel={t('home.addDevice')}
          onPress={() => {
            haptic.tap();
            router.push('/add?fresh=1');
          }}
          style={{ width: 44, height: 44, borderRadius: 22, backgroundColor: c.accent, alignItems: 'center', justifyContent: 'center' }}>
          <Ionicons name="add" size={26} color={c.onAccent} />
        </Pressable>
      </View>

      {devices.length === 0 ? (
        <EmptyState
          icon="blinds"
          title={t('home.noDevicesTitle')}
          body={t('home.noDevicesBody')}
          action={<Button title={t('home.addDevice')} icon="add" onPress={() => router.push('/add?fresh=1')} style={{ marginTop: space.md }} />}
        />
      ) : (
        <>
          <Section>
            <GroupBar ids={devices.map((d) => d.deviceId)} title={t('home.allShutters')} />
          </Section>

          {favorites.length > 0 ? (
            <Section title={t('home.favorites')}>
              {favorites.map((d, i) =>
                (live[d.deviceId]?.channels ?? []).map((ch) => (
                  <Animated.View key={`${d.deviceId}-${ch.ch}`} entering={FadeInDown.delay(i * 40).springify()}>
                    <ShutterCard
                      deviceId={d.deviceId}
                      channel={ch}
                      online={status[d.deviceId] === 'online'}
                      showPosition={d.capabilities.includes('position')}
                      onPress={() => router.push(`/device/${d.deviceId}/shutter/${ch.ch}`)}
                    />
                  </Animated.View>
                )),
              )}
            </Section>
          ) : null}

          {rooms.length > 0 ? (
            <Section title={t('home.rooms')}>
              <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: space.md }}>
                {rooms.map((r) => {
                  const inRoom = devices.filter((d) => d.roomId === r.id);
                  return (
                    <Card key={r.id} onPress={() => router.push('/rooms')} style={{ width: 160, gap: space.sm }}>
                      <View style={{ width: 36, height: 36, borderRadius: radius.sm, backgroundColor: c.accentSoft, alignItems: 'center', justifyContent: 'center' }}>
                        <MaterialCommunityIcons name={DEVICE_ICONS[r.icon]} size={20} color={c.accent} />
                      </View>
                      <Text variant="bodyStrong" numberOfLines={1}>
                        {r.name}
                      </Text>
                      <Text variant="caption" color={c.textMuted}>
                        {t('rooms.deviceCount', { count: inRoom.length })}
                      </Text>
                    </Card>
                  );
                })}
              </View>
            </Section>
          ) : null}

          {favorites.length === 0 ? (
            <Section title={t('tabs.devices')}>
              {devices.slice(0, 4).map((d) => (
                <Card key={d.deviceId} onPress={() => router.push(`/device/${d.deviceId}`)}>
                  <Text variant="bodyStrong">{d.name}</Text>
                </Card>
              ))}
            </Section>
          ) : null}
        </>
      )}
    </Screen>
  );
}
