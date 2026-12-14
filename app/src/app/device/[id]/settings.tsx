// Device Settings: names, travel times, calibration, status light, paired
// phones, pairing window, Wi-Fi change, restart and removal. Values come from
// the device (get_settings) and are validated by it again on save.
import { router, useLocalSearchParams } from 'expo-router';
import { useCallback, useEffect, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { Alert, View } from 'react-native';

import { Button, Field, Group, ListRow, Notice, Screen, Section, Segmented, Text } from '../../../components/ui';
import { haptic } from '../../../lib/haptics';
import { deviceManager } from '../../../lib/net/manager';
import { RequestError } from '../../../lib/protocol/connection';
import { cleanName, DEVICE_NAME_BYTES, SHUTTER_NAME_BYTES } from '../../../lib/text';
import { useApp } from '../../../state/store';
import { space, useTheme } from '../../../theme';

type ShutterSettings = { name: string; travel_up_s: number; travel_down_s: number };
type DeviceSettingsData = { device?: { name?: string }; led?: { brightness?: number }; provisioning?: { pairing_window_s?: number }; shutters?: ShutterSettings[] };
type ClientInfo = { clientId: string; name: string; self: boolean };

const LED_LEVELS = { off: 0, low: 40, mid: 120, high: 255 } as const;
type LedLevel = keyof typeof LED_LEVELS;
function nearestLevel(b: number): LedLevel {
  let best: LedLevel = 'mid';
  for (const k of Object.keys(LED_LEVELS) as LedLevel[]) if (Math.abs(LED_LEVELS[k] - b) < Math.abs(LED_LEVELS[best] - b)) best = k;
  return best;
}

export default function DeviceSettings() {
  const { c } = useTheme();
  const { t } = useTranslation();
  const { id } = useLocalSearchParams<{ id: string }>();
  const device = useApp((s) => s.devices[id]);
  const remote = useApp((s) => s.via[id] === 'remote');
  // Settings are read and written over the local session only.
  const online = useApp((s) => s.status[id] === 'online') && !remote;
  const [data, setData] = useState<DeviceSettingsData | null>(null);
  const [name, setName] = useState('');
  const [shutters, setShutters] = useState<{ name: string; up: string; down: string }[]>([]);
  const [led, setLed] = useState<LedLevel>('mid');
  const [clients, setClients] = useState<ClientInfo[]>([]);
  const [saving, setSaving] = useState(false);
  const [message, setMessage] = useState<{ tone: 'default' | 'danger'; text: string } | null>(null);

  const load = useCallback(async () => {
    try {
      const r = await deviceManager.request(id, 'get_settings');
      const s = r.settings as DeviceSettingsData;
      setData(s);
      setName(s.device?.name ?? '');
      setShutters((s.shutters ?? []).map((x) => ({ name: x.name, up: String(x.travel_up_s), down: String(x.travel_down_s) })));
      setLed(nearestLevel(s.led?.brightness ?? 120));
      const cl = await deviceManager.request(id, 'clients');
      setClients((cl.clients as ClientInfo[]) ?? []);
    } catch {
      // offline: the screen shows the notice and retries when the device is back
    }
  }, [id]);

  useEffect(() => {
    if (online) void load();
  }, [online, load]);

  if (!device) return null;

  const fail = (e: unknown) => {
    haptic.error();
    const detail = e instanceof RequestError ? e.detail || e.code : String(e);
    setMessage({ tone: 'danger', text: t('deviceSettings.rejected', { detail }) });
  };

  const save = async () => {
    if (!data) return;
    setSaving(true);
    setMessage(null);
    try {
      const devName = cleanName(name, DEVICE_NAME_BYTES);
      const channels = shutters.map((s, i) => ({ ch: i + 1, name: cleanName(s.name, SHUTTER_NAME_BYTES) })).filter((x) => x.name);
      await deviceManager.request(id, 'rename', { name: devName, channels });
      const patch = {
        led: { brightness: LED_LEVELS[led] },
        shutters: shutters.map((s) => ({ travel_up_s: Number(s.up.replace(',', '.')), travel_down_s: Number(s.down.replace(',', '.')) })),
      };
      await deviceManager.request(id, 'set_settings', { patch });
      if (devName) useApp.getState().updateDevice(id, { name: devName });
      haptic.success();
      setMessage({ tone: 'default', text: t('common.saved') });
      await load();
    } catch (e) {
      fail(e);
    } finally {
      setSaving(false);
    }
  };

  const confirm = (title: string, body: string, action: () => void, destructive = true) =>
    Alert.alert(title, body, [
      { text: t('common.cancel'), style: 'cancel' },
      { text: t('common.ok'), style: destructive ? 'destructive' : 'default', onPress: action },
    ]);

  const removeClient = async (cl: ClientInfo) => {
    try {
      await deviceManager.request(id, 'client_remove', { clientId: cl.clientId });
      setClients((prev) => prev.filter((x) => x.clientId !== cl.clientId));
      haptic.success();
    } catch (e) {
      fail(e);
    }
  };

  return (
    <Screen footer={online && data ? <Button title={t('common.save')} onPress={() => void save()} loading={saving} /> : undefined}>
      {!online ? <Notice text={remote ? t('deviceSettings.remoteOnly') : t('device.offlineBody')} /> : null}
      {message ? <Notice tone={message.tone} text={message.text} /> : null}

      {data ? (
        <>
          <Section title={t('deviceSettings.general')}>
            <Field label={t('added.deviceName')} value={name} onChangeText={setName} />
            {shutters.map((s, i) => (
              <Field key={i} label={t('added.shutter', { n: i + 1 })} value={s.name} onChangeText={(v) => setShutters((p) => p.map((x, k) => (k === i ? { ...x, name: v } : x)))} />
            ))}
          </Section>

          <Section title={t('deviceSettings.travel')}>
            {shutters.map((s, i) => (
              <View key={i} style={{ gap: space.xs }}>
                <Text variant="caption" color={c.textMuted}>
                  {s.name || t('added.shutter', { n: i + 1 })}
                </Text>
                <View style={{ flexDirection: 'row', gap: space.md }}>
                  <View style={{ flex: 1 }}>
                    <Field label={t('deviceSettings.travelUp')} value={s.up} keyboardType="decimal-pad" onChangeText={(v) => setShutters((p) => p.map((x, k) => (k === i ? { ...x, up: v } : x)))} />
                  </View>
                  <View style={{ flex: 1 }}>
                    <Field label={t('deviceSettings.travelDown')} value={s.down} keyboardType="decimal-pad" onChangeText={(v) => setShutters((p) => p.map((x, k) => (k === i ? { ...x, down: v } : x)))} />
                  </View>
                </View>
              </View>
            ))}
            <Text variant="caption" color={c.textFaint}>
              {t('deviceSettings.travelHint')}
            </Text>
          </Section>

          <Section title={t('deviceSettings.led')}>
            <Segmented<LedLevel>
              value={led}
              onChange={setLed}
              options={[
                { value: 'off', label: '0' },
                { value: 'low', label: '•' },
                { value: 'mid', label: '••' },
                { value: 'high', label: '•••' },
              ]}
            />
          </Section>

          <Section title={t('deviceSettings.calibrate')}>
            <Group>
              {shutters.flatMap((s, i) => [
                <ListRow
                  key={`o${i}`}
                  title={`${s.name || t('added.shutter', { n: i + 1 })}: ${t('deviceSettings.calibrateOpen')}`}
                  onPress={() => deviceManager.request(id, 'calibrate', { ch: i + 1, position: 100 }).then(() => haptic.success(), fail)}
                />,
                <ListRow
                  key={`c${i}`}
                  title={`${s.name || t('added.shutter', { n: i + 1 })}: ${t('deviceSettings.calibrateClosed')}`}
                  onPress={() => deviceManager.request(id, 'calibrate', { ch: i + 1, position: 0 }).then(() => haptic.success(), fail)}
                />,
              ])}
            </Group>
            <Text variant="caption" color={c.textFaint}>
              {t('deviceSettings.calibrateHint')}
            </Text>
          </Section>

          <Section title={t('deviceSettings.apps')}>
            <Group>
              {clients.map((cl) => (
                <ListRow
                  key={cl.clientId}
                  title={cl.name || cl.clientId.slice(0, 8)}
                  subtitle={cl.self ? t('deviceSettings.thisPhone') : undefined}
                  right={cl.self ? undefined : <Button title={t('deviceSettings.removeApp')} kind="danger" compact onPress={() => confirm(t('deviceSettings.removeApp'), cl.name, () => void removeClient(cl))} />}
                />
              ))}
              <ListRow
                title={t('deviceSettings.allowAnother')}
                onPress={() =>
                  deviceManager.request(id, 'pairing_open').then((r) => {
                    haptic.success();
                    setMessage({ tone: 'default', text: t('deviceSettings.allowAnotherBody', { s: Number(r.pairingWindowS ?? 0) }) });
                  }, fail)
                }
              />
            </Group>
          </Section>
        </>
      ) : null}

      <Section title={t('deviceSettings.wifi')}>
        <Group>
          <ListRow
            title={t('deviceSettings.changeWifi')}
            subtitle={t('deviceSettings.changeWifiBody')}
            onPress={() =>
              confirm(t('deviceSettings.changeWifi'), t('deviceSettings.changeWifiBody'), () =>
                deviceManager.request(id, 'provision', { mode: 'softap' }).then(() => {
                  haptic.success();
                  router.push('/add');
                }, fail),
              )
            }
          />
          <ListRow
            title={t('deviceSettings.restart')}
            onPress={() => confirm(t('deviceSettings.restart'), device.name, () => deviceManager.request(id, 'restart').then(() => haptic.success(), fail))}
          />
          <ListRow
            danger
            title={t('deviceSettings.remove')}
            onPress={() =>
              confirm(t('deviceSettings.remove'), t('deviceSettings.removeConfirm', { name: device.name }), async () => {
                await deviceManager.forget(id);
                router.dismissAll();
              })
            }
          />
        </Group>
      </Section>
    </Screen>
  );
}
