// Rooms: create / rename / delete, devices per room, and group control per room.
import { useState } from 'react';
import { useTranslation } from 'react-i18next';
import { Alert, View } from 'react-native';
import Animated, { FadeIn, LinearTransition } from 'react-native-reanimated';
import { useShallow } from 'zustand/react/shallow';

import { DeviceRow } from '../../components/device';
import { GroupBar } from '../../components/shutter';
import { RoomEditor } from '../../components/RoomEditor';
import { Button, Card, EmptyState, IconButton, Section, Screen, Text } from '../../components/ui';
import { deviceList, type Room, useApp } from '../../state/store';
import { space, useTheme } from '../../theme';

export default function Rooms() {
  const { c } = useTheme();
  const { t } = useTranslation();
  const rooms = useApp((s) => s.rooms);
  const devices = useApp(useShallow(deviceList));
  const removeRoom = useApp((s) => s.removeRoom);
  const [editing, setEditing] = useState<Room | null>(null);
  const [open, setOpen] = useState(false);

  const confirmDelete = (r: Room) =>
    Alert.alert(t('common.delete'), t('rooms.deleteConfirm', { name: r.name }), [
      { text: t('common.cancel'), style: 'cancel' },
      { text: t('common.delete'), style: 'destructive', onPress: () => removeRoom(r.id) },
    ]);

  const unassigned = devices.filter((d) => !d.roomId || !rooms.some((r) => r.id === d.roomId));

  return (
    <Screen>
      {rooms.length === 0 ? (
        <EmptyState icon="floor-plan" title={t('rooms.title')} body={t('rooms.empty')} />
      ) : null}
      {rooms.map((r) => {
        const inRoom = devices.filter((d) => d.roomId === r.id);
        return (
          <Animated.View key={r.id} entering={FadeIn} layout={LinearTransition}>
            <Section
              title={`${r.name} · ${t('rooms.deviceCount', { count: inRoom.length })}`}
              action={
                <View style={{ flexDirection: 'row', gap: space.sm }}>
                  <IconButton icon="pencil-outline" label={t('rooms.rename')} size={34} onPress={() => { setEditing(r); setOpen(true); }} />
                  <IconButton icon="trash-can-outline" label={t('common.delete')} tone="danger" size={34} onPress={() => confirmDelete(r)} />
                </View>
              }>
              {inRoom.length > 0 ? <GroupBar ids={inRoom.map((d) => d.deviceId)} title={r.name} /> : null}
              {inRoom.map((d) => (
                <DeviceRow key={d.deviceId} device={d} />
              ))}
              {inRoom.length === 0 ? (
                <Card>
                  <Text variant="caption" color={c.textMuted}>
                    {t('devices.empty')}
                  </Text>
                </Card>
              ) : null}
            </Section>
          </Animated.View>
        );
      })}
      {unassigned.length > 0 && rooms.length > 0 ? (
        <Section title={t('rooms.unassigned')}>
          {unassigned.map((d) => (
            <DeviceRow key={d.deviceId} device={d} />
          ))}
        </Section>
      ) : null}
      <View style={{ marginTop: space.xl }}>
        <Button title={t('rooms.add')} icon="add" kind="secondary" onPress={() => { setEditing(null); setOpen(true); }} />
      </View>
      <RoomEditor room={editing} visible={open} onClose={() => setOpen(false)} />
    </Screen>
  );
}
