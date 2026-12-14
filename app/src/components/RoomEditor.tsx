import { randomUUID } from 'expo-crypto';
import { useState } from 'react';
import { useTranslation } from 'react-i18next';
import { Modal, Pressable, View } from 'react-native';

import { type DeviceIcon, type Room, useApp } from '../state/store';
import { radius, space, useTheme } from '../theme';
import { Button, Field, IconPicker, Text } from './ui';

export function RoomEditor({ room, visible, onClose, onSaved }: { room: Room | null; visible: boolean; onClose: () => void; onSaved?: (id: string) => void }) {
  const { c } = useTheme();
  const { t } = useTranslation();
  const addRoom = useApp((s) => s.addRoom);
  const updateRoom = useApp((s) => s.updateRoom);
  const [name, setName] = useState(room?.name ?? '');
  const [icon, setIcon] = useState<DeviceIcon>(room?.icon ?? 'home');
  const save = () => {
    const n = name.trim().slice(0, 40);
    if (!n) return;
    if (room) updateRoom(room.id, { name: n, icon });
    else {
      const id = randomUUID();
      addRoom({ id, name: n, icon });
      onSaved?.(id);
    }
    onClose();
  };
  return (
    <Modal visible={visible} transparent animationType="fade" onRequestClose={onClose} onShow={() => { setName(room?.name ?? ''); setIcon(room?.icon ?? 'home'); }}>
      <Pressable style={{ flex: 1, backgroundColor: c.overlay, justifyContent: 'center', padding: space.xl }} onPress={onClose}>
        <Pressable style={{ backgroundColor: c.surface, borderRadius: radius.xl, padding: space.xl, gap: space.lg }} onPress={() => undefined}>
          <Text variant="heading">{room ? t('rooms.rename') : t('rooms.newRoom')}</Text>
          <Field label={t('common.name')} value={name} onChangeText={setName} autoFocus maxLength={40} returnKeyType="done" onSubmitEditing={save} />
          <IconPicker value={icon} onChange={setIcon} />
          <View style={{ flexDirection: 'row', gap: space.sm }}>
            <Button title={t('common.cancel')} kind="secondary" onPress={onClose} style={{ flex: 1 }} />
            <Button title={t('common.save')} onPress={save} disabled={!name.trim()} style={{ flex: 1 }} />
          </View>
        </Pressable>
      </Pressable>
    </Modal>
  );
}
