// App settings: appearance, language (with RTL), haptics, phone name, setup options.
import { reloadAppAsync } from 'expo';
import Constants from 'expo-constants';
import { router } from 'expo-router';
import { useState } from 'react';
import { useTranslation } from 'react-i18next';
import { Alert, View } from 'react-native';

import { Field, Group, ListRow, Notice, Screen, Section, Segmented, SwitchRow } from '../../components/ui';
import { CLIENT_NAME_BYTES, cleanName } from '../../lib/text';
import { applyDirection, initI18n, LANG_NAMES, LANGS } from '../../i18n';
import { type LanguagePref, type ThemePref, useApp } from '../../state/store';
import { space } from '../../theme';

export default function Settings() {
  const { t } = useTranslation();
  const settings = useApp((s) => s.settings);
  const setSettings = useApp((s) => s.setSettings);
  const [phoneName, setPhoneName] = useState(settings.clientName);

  const changeLanguage = (language: LanguagePref) => {
    setSettings({ language });
    const lang = initI18n(language);
    void applyDirection(lang).then((reload) => {
      if (reload) Alert.alert(t('settings.language'), t('settings.restartNote'), [{ text: t('common.ok'), onPress: () => void reloadAppAsync('language') }]);
    });
  };

  return (
    <Screen>
      <Section title={t('settings.appearance')}>
        <Segmented<ThemePref>
          value={settings.theme}
          onChange={(theme) => setSettings({ theme })}
          options={[
            { value: 'system', label: t('settings.themeSystem') },
            { value: 'light', label: t('settings.themeLight') },
            { value: 'dark', label: t('settings.themeDark') },
          ]}
        />
      </Section>
      <Section title={t('settings.language')}>
        <Segmented<LanguagePref>
          value={settings.language}
          onChange={changeLanguage}
          options={[{ value: 'system', label: t('settings.languageSystem') }, ...LANGS.map((l) => ({ value: l as LanguagePref, label: LANG_NAMES[l] }))]}
        />
      </Section>
      <Section>
        <Group>
          <SwitchRow title={t('settings.haptics')} value={settings.haptics} onChange={(haptics) => setSettings({ haptics })} />
        </Group>
      </Section>
      <Section title={t('settings.setup')}>
        <View style={{ gap: space.md }}>
          <Field
            label={t('settings.phoneName')}
            hint={t('settings.phoneNameHint')}
            value={phoneName}
            onChangeText={setPhoneName}
            onEndEditing={() => setSettings({ clientName: cleanName(phoneName, CLIENT_NAME_BYTES) })}
          />
          <Group>
            <SwitchRow title={t('settings.ezFallback')} value={settings.ezFallbackToAp} onChange={(ezFallbackToAp) => setSettings({ ezFallbackToAp })} />
          </Group>
        </View>
      </Section>
      <Section title={t('settings.remote')}>
        <Group>
          <ListRow
            title={t('remote.title')}
            subtitle={t('remote.intro')}
            value={settings.haUrl ? t('settings.remoteOn') : t('settings.remoteOff')}
            onPress={() => router.push('/remote')}
          />
        </Group>
      </Section>
      <Section title={t('settings.about')}>
        <Group>
          <ListRow title={t('settings.version')} value={Constants.expoConfig?.version ?? '-'} />
        </Group>
        <Notice icon="lock-closed-outline" text={t('settings.privacy')} />
      </Section>
    </Screen>
  );
}
