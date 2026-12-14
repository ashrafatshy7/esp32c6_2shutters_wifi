// SmartConfig (EZ mode) setup instructions.
import { router } from 'expo-router';
import { useTranslation } from 'react-i18next';

import { Steps } from '../../components/steps';
import { Button, Notice, Screen, Text } from '../../components/ui';
import { nativeAvailable } from '../../../modules/smarthome-native';
import { usePairing } from '../../state/pairing';
import { space } from '../../theme';

export default function EzSetup() {
  const { t } = useTranslation();
  const setMethod = usePairing((s) => s.setMethod);
  const start = () => {
    setMethod('ez');
    router.push('/add/progress');
  };
  return (
    <Screen footer={<Button title={t('ez.confirm')} icon="checkmark" onPress={start} disabled={!nativeAvailable()} />}>
      <Text variant="title">{t('ez.title')}</Text>
      <Steps
        style={{ marginTop: space.xl }}
        items={[t('ez.step1'), t('ez.instruction'), t('ez.step3')]}
        emphasize={1}
        visual="ez"
      />
      <Notice text={t('ez.note')} />
      {!nativeAvailable() ? <Notice tone="danger" text={t('common.nativeMissing')} /> : null}
    </Screen>
  );
}
