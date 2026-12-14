// Device Details: live shutters (kept in sync with the physical buttons and
// the RF remote through the device's state events), status and information.
import { router, Stack, useLocalSearchParams } from 'expo-router';
import { useTranslation } from 'react-i18next';
import { View } from 'react-native';
import Animated, { FadeInDown } from 'react-native-reanimated';

import { useStatusText } from '../../../components/device';
import { ShutterCard, ShutterControls } from '../../../components/shutter';
import { Button, Card, Group, ListRow, Notice, Screen, Section, StatusDot, Text } from '../../../components/ui';
import { formatUptime } from '../../../lib/format';
import { haptic } from '../../../lib/haptics';
import { deviceManager } from '../../../lib/net/manager';
import { useApp } from '../../../state/store';
import { space, useTheme } from '../../../theme';

export default function DeviceDetails() {
  const { c } = useTheme();
  const { t } = useTranslation();
  const { id } = useLocalSearchParams<{ id: string }>();
  const device = useApp((s) => s.devices[id]);
  const status = useApp((s) => s.status[id]);
  const live = useApp((s) => s.live[id]);
  const via = useApp((s) => s.via[id]);
  const room = useApp((s) => s.rooms.find((r) => r.id === s.devices[id]?.roomId));
  const statusText = useStatusText();
  if (!device) return null;
  const online = status === 'online';
  const remote = via === 'remote';
  const net = remote ? undefined : live?.net; // only known from a local session
  const showPosition = device.capabilities.includes('position');

  return (
    <Screen>
      <Stack.Screen options={{ title: device.name }} />
      <Card style={{ gap: space.sm }}>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: space.sm }}>
          <StatusDot status={status ?? 'idle'} />
          <Text variant="bodyStrong" style={{ flex: 1 }}>
            {statusText(status, via)}
            {room ? ` · ${room.name}` : ''}
          </Text>
          {online ? <ShutterControls deviceId={id} ch="all" /> : null}
        </View>
        {online && remote ? <Notice icon="globe-outline" text={t('device.remoteBody')} /> : null}
        {status === 'offline' || status === 'idle' ? <Notice text={t('device.offlineBody')} /> : null}
        {status === 'unauthorized' ? <Notice tone="danger" text={t('device.unauthorizedBody')} /> : null}
        {!online && status !== 'unauthorized' ? <Button title={t('device.reconnect')} kind="secondary" icon="refresh" compact onPress={() => deviceManager.reconnect(id)} /> : null}
      </Card>

      <Section title={t('device.shutters')}>
        {(live?.channels ?? []).map((ch, i) => (
          <Animated.View key={ch.ch} entering={FadeInDown.delay(i * 50).springify()}>
            <ShutterCard deviceId={id} channel={ch} online={online} showPosition={showPosition} onPress={() => router.push(`/device/${id}/shutter/${ch.ch}`)} />
          </Animated.View>
        ))}
        {!live ? (
          <Card>
            <Text variant="caption" color={c.textMuted}>
              {t('common.connecting')}
            </Text>
          </Card>
        ) : null}
        {showPosition && live ? (
          <Text variant="caption" color={c.textFaint}>
            {t('device.positionNote')}
          </Text>
        ) : null}
      </Section>

      <Section title={t('device.details')}>
        <Group>
          <ListRow title={t('device.deviceId')} value={device.deviceId} />
          <ListRow title={t('device.network')} value={net?.ssid || '-'} />
          <ListRow title={t('device.signal')} value={net ? `${net.rssi} dBm` : '-'} />
          <ListRow title={t('device.address')} value={net?.ip || device.host} />
          <ListRow title={t('device.firmware')} value={live?.fw || device.firmware} />
          <ListRow title={t('device.uptime')} value={live && !remote ? formatUptime(live.uptimeS) : '-'} />
          <ListRow
            title={t('device.mqtt')}
            value={remote ? (online ? t('common.online') : t('common.offline')) : net?.mqtt === 'off' ? t('device.mqttOff') : net?.mqtt === 'connected' ? t('common.online') : net ? t('common.offline') : '-'}
          />
        </Group>
      </Section>

      <Section>
        <Group>
          <ListRow
            title={t('device.identify')}
            subtitle={t('device.identifyBody')}
            onPress={() => deviceManager.request(id, 'identify').then(() => haptic.success(), () => haptic.error())}
          />
          <ListRow title={t('device.settings')} onPress={() => router.push(`/device/${id}/settings`)} />
        </Group>
      </Section>
    </Screen>
  );
}
