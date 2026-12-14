// All devices, with search.
import { router } from 'expo-router';
import { useState } from 'react';
import { useTranslation } from 'react-i18next';
import { View } from 'react-native';
import Animated, { FadeInDown, LinearTransition } from 'react-native-reanimated';
import { useShallow } from 'zustand/react/shallow';

import { DeviceRow } from '../../components/device';
import { Button, EmptyState, Field, Screen } from '../../components/ui';
import { deviceList, useApp } from '../../state/store';
import { space } from '../../theme';

export default function Devices() {
  const { t } = useTranslation();
  const devices = useApp(useShallow(deviceList));
  const [q, setQ] = useState('');
  const shown = q.trim() ? devices.filter((d) => d.name.toLowerCase().includes(q.trim().toLowerCase()) || d.deviceId.includes(q.trim().toUpperCase())) : devices;
  return (
    <Screen>
      {devices.length === 0 ? (
        <EmptyState icon="devices" title={t('devices.empty')} body={t('home.noDevicesBody')} action={<Button title={t('home.addDevice')} icon="add" onPress={() => router.push('/add?fresh=1')} />} />
      ) : (
        <View style={{ gap: space.md }}>
          {devices.length > 5 ? <Field label={t('devices.search')} value={q} onChangeText={setQ} autoCorrect={false} /> : null}
          {shown.map((d, i) => (
            <Animated.View key={d.deviceId} entering={FadeInDown.delay(i * 30)} layout={LinearTransition}>
              <DeviceRow device={d} />
            </Animated.View>
          ))}
          <Button title={t('home.addDevice')} icon="add" kind="secondary" onPress={() => router.push('/add?fresh=1')} />
        </View>
      )}
    </Screen>
  );
}
