// Shutter Control: one shutter, large. The window can be dragged to a position
// (top = fully open) when the device reports the "position" capability; the
// position is an estimate from the travel times and is labelled as such.
import { MaterialCommunityIcons } from '@expo/vector-icons';
import { Stack, useLocalSearchParams } from 'expo-router';
import { useRef, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { PanResponder, Pressable, View } from 'react-native';
import Animated, { useAnimatedStyle, withTiming } from 'react-native-reanimated';

import { useChannelLabel } from '../../../../components/shutter';
import { Notice, Screen, Text } from '../../../../components/ui';
import { haptic } from '../../../../lib/haptics';
import { deviceManager } from '../../../../lib/net/manager';
import type { ShutterAction } from '../../../../lib/protocol/types';
import { useApp } from '../../../../state/store';
import { radius, space, useTheme } from '../../../../theme';

const H = 320;
const SLATS = 14;

export default function ShutterControl() {
  const { c } = useTheme();
  const { t } = useTranslation();
  const { id, ch: chParam } = useLocalSearchParams<{ id: string; ch: string }>();
  const chNum = Number(chParam);
  const device = useApp((s) => s.devices[id]);
  const channel = useApp((s) => s.live[id]?.channels.find((x) => x.ch === chNum));
  const online = useApp((s) => s.status[id] === 'online');
  const label = useChannelLabel();
  const [drag, setDrag] = useState<number | null>(null);
  const lastHaptic = useRef(-1);
  const canPosition = !!device?.capabilities.includes('position');

  const send = (action: ShutterAction, position?: number) => {
    if (!online) return haptic.warning();
    deviceManager.shutter(id, chNum, action, position).catch(() => haptic.error());
  };
  const sendRef = useRef(send);
  sendRef.current = send;

  const posFromY = (y: number) => Math.round(Math.min(100, Math.max(0, 100 - (y / H) * 100)));
  const pan = useRef(
    PanResponder.create({
      onStartShouldSetPanResponder: () => true,
      onMoveShouldSetPanResponder: () => true,
      onPanResponderGrant: (e) => setDrag(posFromY(e.nativeEvent.locationY)),
      onPanResponderMove: (e) => {
        const p = posFromY(e.nativeEvent.locationY);
        if (Math.floor(p / 10) !== lastHaptic.current) {
          lastHaptic.current = Math.floor(p / 10);
          haptic.tap();
        }
        setDrag(p);
      },
      onPanResponderRelease: (e) => {
        const p = posFromY(e.nativeEvent.locationY);
        setDrag(null);
        sendRef.current('position', p);
      },
      onPanResponderTerminate: () => setDrag(null),
    }),
  ).current;
  const live = channel?.position ?? 0;
  const shown = drag ?? live;
  const cover = useAnimatedStyle(() => ({ height: withTiming(((100 - shown) / 100) * H, { duration: drag === null ? 400 : 0 }) }), [shown, drag]);

  if (!device || !channel) return null;

  return (
    <Screen>
      <Stack.Screen options={{ title: channel.name }} />
      <View style={{ alignItems: 'center', gap: space.xs }}>
        <Text variant="display">{canPosition ? `${Math.round(shown)}%` : label(channel)}</Text>
        <Text variant="body" color={channel.motion === 'idle' ? c.textMuted : c.accent}>
          {drag !== null ? t('device.setPosition', { p: drag }) : canPosition ? `${label(channel)} · ${t('common.estimated')}` : device.name}
        </Text>
      </View>

      <View style={{ flexDirection: 'row', alignItems: 'center', justifyContent: 'center', gap: space.xl, marginTop: space.xl }}>
        <View
          {...(canPosition && online ? pan.panHandlers : {})}
          accessible
          accessibilityRole="adjustable"
          accessibilityLabel={channel.name}
          accessibilityValue={{ min: 0, max: 100, now: Math.round(live) }}
          accessibilityActions={[{ name: 'increment' }, { name: 'decrement' }]}
          onAccessibilityAction={(e) => send('position', Math.min(100, Math.max(0, Math.round(live) + (e.nativeEvent.actionName === 'increment' ? 10 : -10))))}
          style={{ width: 200, height: H + 12, borderRadius: radius.lg, borderWidth: 6, borderColor: c.surfaceAlt, backgroundColor: c.shutterSky, overflow: 'hidden', opacity: online ? 1 : 0.5 }}>
          <Animated.View style={[{ position: 'absolute', top: 0, left: 0, right: 0 }, cover]}>
            <View style={{ flex: 1 }}>
              {Array.from({ length: SLATS }).map((_, i) => (
                <View key={i} style={{ flex: 1, backgroundColor: c.shutterSlat, borderBottomWidth: 1.5, borderBottomColor: c.surface }} />
              ))}
            </View>
            <View style={{ height: 10, backgroundColor: c.textMuted }} />
          </Animated.View>
          {channel.target !== undefined && drag === null ? (
            <View pointerEvents="none" style={{ position: 'absolute', left: 0, right: 0, top: ((100 - channel.target) / 100) * H, height: 2, backgroundColor: c.accent }} />
          ) : null}
        </View>

        <View style={{ gap: space.md }}>
          <BigButton icon="chevron-up" label={t('common.open')} onPress={() => send('open')} />
          <BigButton icon="stop" label={t('common.stop')} onPress={() => send('stop')} accent />
          <BigButton icon="chevron-down" label={t('common.close')} onPress={() => send('close')} />
        </View>
      </View>

      {canPosition ? (
        <View style={{ flexDirection: 'row', justifyContent: 'center', gap: space.sm, marginTop: space.xl }}>
          {[0, 25, 50, 75, 100].map((p) => (
            <Pressable
              key={p}
              accessibilityRole="button"
              onPress={() => {
                haptic.tap();
                send('position', p);
              }}
              style={{ paddingHorizontal: 14, paddingVertical: 10, borderRadius: radius.pill, backgroundColor: Math.round(live) === p ? c.accent : c.surfaceAlt }}>
              <Text variant="caption" color={Math.round(live) === p ? c.onAccent : c.text}>
                {p}%
              </Text>
            </Pressable>
          ))}
        </View>
      ) : null}
      <View style={{ marginTop: space.xl, gap: space.sm }}>
        {canPosition ? <Notice text={t('device.positionNote')} /> : null}
        {!online ? <Notice text={t('device.offlineBody')} /> : null}
      </View>
    </Screen>
  );
}

function BigButton({ icon, label, onPress, accent }: { icon: React.ComponentProps<typeof MaterialCommunityIcons>['name']; label: string; onPress: () => void; accent?: boolean }) {
  const { c } = useTheme();
  return (
    <Pressable
      accessibilityRole="button"
      accessibilityLabel={label}
      onPress={() => {
        haptic.press();
        onPress();
      }}
      style={({ pressed }) => ({ width: 76, height: 76, borderRadius: 38, alignItems: 'center', justifyContent: 'center', backgroundColor: accent ? c.accent : c.surface, transform: [{ scale: pressed ? 0.93 : 1 }], borderWidth: accent ? 0 : 1, borderColor: c.border })}>
      <MaterialCommunityIcons name={icon} size={34} color={accent ? c.onAccent : c.text} />
    </Pressable>
  );
}
