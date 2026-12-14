import { MaterialCommunityIcons } from '@expo/vector-icons';
import { router } from 'expo-router';
import { useTranslation } from 'react-i18next';
import { View } from 'react-native';

import type { ConnStatus } from '../lib/protocol/connection';
import { type Device, useApp, type Via } from '../state/store';
import { radius, space, useTheme } from '../theme';
import { Card, Chevron, DEVICE_ICONS, StatusDot, Text } from './ui';

export function useStatusText() {
  const { t } = useTranslation();
  return (s: ConnStatus | undefined, via?: Via) =>
    s === 'online' ? (via === 'remote' ? t('common.onlineRemote') : t('common.online')) : s === 'connecting' ? t('common.connecting') : s === 'unauthorized' ? t('common.unauthorized') : s === 'offline' ? t('common.offline') : t('common.idle');
}

export function DeviceRow({ device }: { device: Device }) {
  const { c } = useTheme();
  const status = useApp((s) => s.status[device.deviceId]);
  const room = useApp((s) => s.rooms.find((r) => r.id === device.roomId));
  const live = useApp((s) => s.live[device.deviceId]);
  const via = useApp((s) => s.via[device.deviceId]);
  const statusText = useStatusText();
  const moving = live?.channels.some((ch) => ch.motion !== 'idle');
  return (
    <Card onPress={() => router.push(`/device/${device.deviceId}`)}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: space.md }}>
        <View style={{ width: 44, height: 44, borderRadius: radius.md, backgroundColor: c.accentSoft, alignItems: 'center', justifyContent: 'center' }}>
          <MaterialCommunityIcons name={DEVICE_ICONS[device.icon]} size={24} color={c.accent} />
        </View>
        <View style={{ flex: 1, gap: 3 }}>
          <Text variant="bodyStrong" numberOfLines={1}>
            {device.name}
          </Text>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
            <StatusDot status={status ?? 'idle'} />
            <Text variant="caption" color={moving ? c.accent : c.textMuted} numberOfLines={1}>
              {statusText(status, via)}
              {room ? ` · ${room.name}` : ''}
            </Text>
          </View>
        </View>
        <Chevron />
      </View>
    </Card>
  );
}
