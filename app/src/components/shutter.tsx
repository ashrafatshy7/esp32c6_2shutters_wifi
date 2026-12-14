import { MaterialCommunityIcons } from '@expo/vector-icons';
import { useEffect } from 'react';
import { useTranslation } from 'react-i18next';
import { StyleSheet, View } from 'react-native';
import Animated, { Easing, useAnimatedStyle, useSharedValue, withRepeat, withTiming } from 'react-native-reanimated';

import { deviceManager } from '../lib/net/manager';
import type { ChannelState } from '../lib/protocol/types';
import { haptic } from '../lib/haptics';
import { radius, space, useTheme } from '../theme';
import { Card, IconButton, Text } from './ui';

const SLATS = 9;

// A window whose shutter covers (100 - position)% of it. Animates to the live
// position; while the motor runs the slats pulse gently.
export function ShutterVisual({ position, motion, size = 72 }: { position: number; motion: ChannelState['motion']; size?: number }) {
  const { c } = useTheme();
  const cover = useSharedValue(100 - position);
  const pulse = useSharedValue(1);
  useEffect(() => {
    cover.value = withTiming(100 - position, { duration: 450, easing: Easing.out(Easing.cubic) });
  }, [position, cover]);
  useEffect(() => {
    pulse.value = motion === 'idle' ? withTiming(1, { duration: 200 }) : withRepeat(withTiming(0.75, { duration: 600 }), -1, true);
  }, [motion, pulse]);
  const curtain = useAnimatedStyle(() => ({ height: `${cover.value}%`, opacity: pulse.value }));
  const h = size * 1.15;
  return (
    <View style={[styles.frame, { width: size, height: h, borderColor: c.border, backgroundColor: c.shutterSky }]}>
      <Animated.View style={[styles.curtain, curtain]}>
        {Array.from({ length: SLATS }).map((_, i) => (
          <View key={i} style={{ flex: 1, backgroundColor: c.shutterSlat, borderBottomWidth: 1, borderBottomColor: c.surface }} />
        ))}
      </Animated.View>
    </View>
  );
}

export function useChannelLabel() {
  const { t } = useTranslation();
  return (ch: ChannelState) => {
    if (ch.motion === 'opening') return t('device.opening');
    if (ch.motion === 'closing') return t('device.closing');
    if (ch.state === 'open') return t('device.openState');
    if (ch.state === 'closed') return t('device.closedState');
    return t('device.stopped');
  };
}

export function ShutterControls({ deviceId, ch, disabled }: { deviceId: string; ch: number | 'all'; disabled?: boolean }) {
  const { t } = useTranslation();
  const send = (action: 'open' | 'close' | 'stop') => {
    if (disabled) return haptic.warning();
    deviceManager.shutter(deviceId, ch, action).catch(() => haptic.error());
  };
  return (
    <View style={styles.controls}>
      <IconButton icon="chevron-up" label={t('common.open')} onPress={() => send('open')} />
      <IconButton icon="stop" label={t('common.stop')} tone="accent" onPress={() => send('stop')} />
      <IconButton icon="chevron-down" label={t('common.close')} onPress={() => send('close')} />
    </View>
  );
}

export function ShutterCard({
  deviceId,
  channel,
  online,
  onPress,
  showPosition,
}: {
  deviceId: string;
  channel: ChannelState;
  online: boolean;
  onPress?: () => void;
  showPosition: boolean;
}) {
  const { c } = useTheme();
  const { t } = useTranslation();
  const label = useChannelLabel();
  return (
    <Card onPress={onPress} style={{ opacity: online ? 1 : 0.55 }}>
      <View style={styles.cardRow}>
        <ShutterVisual position={showPosition ? channel.position : 50} motion={channel.motion} size={54} />
        <View style={{ flex: 1, gap: 2 }}>
          <Text variant="bodyStrong" numberOfLines={1}>
            {channel.name}
          </Text>
          <Text variant="caption" color={channel.motion === 'idle' ? c.textMuted : c.accent}>
            {online ? label(channel) : t('common.offline')}
            {online && showPosition ? ` · ${Math.round(channel.position)}% (${t('common.estimated')})` : ''}
          </Text>
        </View>
        <ShutterControls deviceId={deviceId} ch={channel.ch} disabled={!online} />
      </View>
    </Card>
  );
}

export function GroupBar({ ids, title }: { ids: string[]; title: string }) {
  const { c } = useTheme();
  const { t } = useTranslation();
  const run = (a: 'open' | 'close' | 'stop') => {
    void deviceManager.group(ids, a).then((r) => r.some((x) => x.status === 'rejected') && haptic.warning());
  };
  return (
    <Card style={{ paddingVertical: space.md }}>
      <View style={styles.cardRow}>
        <View style={{ width: 40, height: 40, borderRadius: 20, backgroundColor: c.accentSoft, alignItems: 'center', justifyContent: 'center' }}>
          <MaterialCommunityIcons name="blinds" size={22} color={c.accent} />
        </View>
        <Text variant="bodyStrong" style={{ flex: 1 }} numberOfLines={1}>
          {title}
        </Text>
        <View style={styles.controls}>
          <IconButton icon="chevron-up" label={t('home.openAll')} onPress={() => run('open')} size={40} />
          <IconButton icon="stop" label={t('home.stopAll')} tone="accent" onPress={() => run('stop')} size={40} />
          <IconButton icon="chevron-down" label={t('home.closeAll')} onPress={() => run('close')} size={40} />
        </View>
      </View>
    </Card>
  );
}

const styles = StyleSheet.create({
  frame: { borderWidth: 3, borderRadius: radius.sm, overflow: 'hidden' },
  curtain: { position: 'absolute', top: 0, left: 0, right: 0 },
  controls: { flexDirection: 'row', gap: space.sm },
  cardRow: { flexDirection: 'row', alignItems: 'center', gap: space.md },
});
