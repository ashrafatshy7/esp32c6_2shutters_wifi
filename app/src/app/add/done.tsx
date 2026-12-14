// Device Added: name, room, icon, shutter names and favorite. Names are sent
// to the device too, so Home Assistant, the web page and other phones show them.
import { Ionicons } from '@expo/vector-icons';
import { router } from 'expo-router';
import { useState } from 'react';
import { useTranslation } from 'react-i18next';
import { Pressable, View } from 'react-native';
import Animated, { ZoomIn } from 'react-native-reanimated';

import { RoomEditor } from '../../components/RoomEditor';
import { Button, Field, Group, IconPicker, Notice, Screen, Section, SwitchRow, Text } from '../../components/ui';
import { haptic } from '../../lib/haptics';
import { deviceManager } from '../../lib/net/manager';
import { cleanName, DEVICE_NAME_BYTES, SHUTTER_NAME_BYTES } from '../../lib/text';
import { usePairing } from '../../state/pairing';
import { type DeviceIcon, useApp } from '../../state/store';
import { radius, space, useTheme } from '../../theme';

export default function DeviceAdded() {
  const { c } = useTheme();
  const { t } = useTranslation();
  const result = usePairing((s) => s.result);
  const id = result?.info.deviceId ?? '';
  const device = useApp((s) => s.devices[id]);
  const rooms = useApp((s) => s.rooms);
  const updateDevice = useApp((s) => s.updateDevice);
  const channels = result?.state?.channels ?? [];
  const [name, setName] = useState(device?.name ?? '');
  const [roomId, setRoomId] = useState<string | null>(device?.roomId ?? null);
  const [icon, setIcon] = useState<DeviceIcon>(device?.icon ?? 'blinds');
  const [favorite, setFavorite] = useState(device?.favorite ?? true);
  const [names, setNames] = useState<string[]>(channels.map((ch) => ch.name));
  const [roomOpen, setRoomOpen] = useState(false);
  const [saving, setSaving] = useState(false);
  const [warn, setWarn] = useState<string | null>(null);

  if (!result || !device) return null;

  const finish = async () => {
    setSaving(true);
    const devName = cleanName(name, DEVICE_NAME_BYTES) || device.name;
    updateDevice(id, { name: devName, roomId, icon, favorite });
    const chans = channels
      .map((ch, i) => ({ ch: ch.ch, name: cleanName(names[i] ?? '', SHUTTER_NAME_BYTES) }))
      .filter((x, i) => x.name && x.name !== channels[i].name);
    // A second press after a failed rename finishes anyway (names stay in the app).
    if (!warn && (devName !== result.state?.name || chans.length > 0)) {
      try {
        if (!(await deviceManager.waitOnline(id, 10000))) throw new Error('offline');
        await deviceManager.request(id, 'rename', { name: devName, channels: chans });
      } catch {
        setSaving(false);
        setWarn(t('common.error'));
        haptic.warning();
        return;
      }
    }
    haptic.success();
    usePairing.getState().reset();
    router.dismissAll();
    router.push(`/device/${id}`);
  };

  return (
    <Screen footer={<Button title={t('added.finish')} onPress={() => void finish()} loading={saving} />}>
      <View style={{ alignItems: 'center', gap: space.md, marginTop: space.md }}>
        <Animated.View entering={ZoomIn.springify().damping(12)} style={{ width: 84, height: 84, borderRadius: 42, backgroundColor: c.success, alignItems: 'center', justifyContent: 'center' }}>
          <Ionicons name="checkmark" size={46} color="#fff" />
        </Animated.View>
        <Text variant="title" center>
          {t('added.title')}
        </Text>
        <Text variant="body" color={c.textMuted} center>
          {t('added.body')}
        </Text>
      </View>
      <Section>
        <Field label={t('added.deviceName')} value={name} onChangeText={setName} />
      </Section>
      <Section title={t('common.room')}>
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: space.sm }}>
          {[{ id: null as string | null, name: t('common.noRoom') }, ...rooms].map((r) => {
            const on = r.id === roomId;
            return (
              <Pressable
                key={r.id ?? 'none'}
                accessibilityRole="button"
                accessibilityState={{ selected: on }}
                onPress={() => {
                  haptic.tap();
                  setRoomId(r.id);
                }}
                style={{ paddingHorizontal: 14, paddingVertical: 9, borderRadius: radius.pill, backgroundColor: on ? c.accent : c.surfaceAlt }}>
                <Text variant="caption" color={on ? c.onAccent : c.text}>
                  {r.name}
                </Text>
              </Pressable>
            );
          })}
          <Pressable accessibilityRole="button" onPress={() => setRoomOpen(true)} style={{ paddingHorizontal: 14, paddingVertical: 9, borderRadius: radius.pill, borderWidth: 1, borderColor: c.border }}>
            <Text variant="caption" color={c.accent}>
              {t('added.newRoom')}
            </Text>
          </Pressable>
        </View>
      </Section>
      <Section title={t('added.icon')}>
        <IconPicker value={icon} onChange={setIcon} />
      </Section>
      {channels.length > 0 ? (
        <Section title={t('added.shutterNames')}>
          {channels.map((ch, i) => (
            <Field
              key={ch.ch}
              label={t('added.shutter', { n: ch.ch })}
              value={names[i] ?? ''}
              onChangeText={(v) => setNames((prev) => prev.map((p, k) => (k === i ? v : p)))}
            />
          ))}
        </Section>
      ) : null}
      <Section>
        <Group>
          <SwitchRow title={t('added.favorite')} value={favorite} onChange={setFavorite} />
        </Group>
      </Section>
      {warn ? <View style={{ marginTop: space.md }}><Notice tone="warning" text={warn} /></View> : null}
      <RoomEditor room={null} visible={roomOpen} onClose={() => setRoomOpen(false)} onSaved={(rid) => setRoomId(rid)} />
    </Screen>
  );
}
