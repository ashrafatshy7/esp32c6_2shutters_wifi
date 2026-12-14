// SoftAP (AP mode) setup instructions.
import { router } from 'expo-router';
import { useTranslation } from 'react-i18next';
import { Platform, View } from 'react-native';

import { Steps } from '../../components/steps';
import { Button, Notice, Screen, Text } from '../../components/ui';
import { apSsidFor } from '../../lib/crypto/pairing';
import { usePairing } from '../../state/pairing';
import { space } from '../../theme';

export default function ApSetup() {
  const { t } = useTranslation();
  const info = usePairing((s) => s.info);
  const setMethod = usePairing((s) => s.setMethod);
  const start = () => {
    setMethod('ap');
    router.push('/add/progress');
  };
  return (
    <Screen footer={<Button title={t('ap.confirm')} icon="checkmark" onPress={start} disabled={!info} />}>
      <Text variant="title">{t('ap.title')}</Text>
      <Steps style={{ marginTop: space.xl }} items={[t('ap.step1'), t('ap.instruction'), t('ap.step3')]} emphasize={1} visual="ap" />
      <View style={{ gap: space.sm }}>
        {info ? <Notice icon="lock-closed-outline" text={t('ap.network', { ssid: apSsidFor(info.deviceId) })} /> : null}
        {Platform.OS === 'ios' ? <Notice text={t('ap.iosNote')} /> : null}
      </View>
    </Screen>
  );
}
