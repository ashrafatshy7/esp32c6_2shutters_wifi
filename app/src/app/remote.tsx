// Remote access: the user's Home Assistant address and a long-lived access
// token, used to control the shutters away from home. "Test and save" connects
// once to check both before anything is saved. The token goes to the phone's
// secure storage only; the address is a normal setting.
import { useEffect, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { View } from 'react-native';

import { Button, Field, Notice, Screen, Section, Text } from '../components/ui';
import { HaError } from '../lib/ha/client';
import { looksLikeToken, normalizeHaUrl } from '../lib/ha/mapping';
import { HaRemote } from '../lib/ha/remote';
import { haptic } from '../lib/haptics';
import { deviceManager } from '../lib/net/manager';
import { deleteHaToken, loadHaToken, saveHaToken } from '../state/secure';
import { deviceList, useApp } from '../state/store';
import { space, useTheme } from '../theme';

export default function RemoteAccess() {
  const { c } = useTheme();
  const { t } = useTranslation();
  const haUrl = useApp((s) => s.settings.haUrl);
  const setSettings = useApp((s) => s.setSettings);
  const [url, setUrl] = useState(haUrl);
  const [token, setToken] = useState('');
  const [hasToken, setHasToken] = useState(false);
  const [busy, setBusy] = useState(false);
  const [urlError, setUrlError] = useState<string | null>(null);
  const [tokenError, setTokenError] = useState<string | null>(null);
  const [message, setMessage] = useState<{ tone: 'default' | 'warning' | 'danger'; text: string } | null>(null);

  useEffect(() => {
    void loadHaToken().then((tok) => setHasToken(!!tok));
  }, []);

  const testAndSave = async () => {
    setMessage(null);
    const base = normalizeHaUrl(url);
    setUrlError(base ? null : t('remote.badUrl'));
    const typed = token.trim();
    const tokenOk = typed ? looksLikeToken(typed) : hasToken;
    setTokenError(tokenOk ? null : t('remote.badToken'));
    if (!base || !tokenOk) return;
    setBusy(true);
    try {
      const tok = typed || (await loadHaToken()) || '';
      const devices = deviceList(useApp.getState());
      const r = await HaRemote.test({ url: base, token: tok }, devices.map((d) => d.deviceId));
      if (typed) await saveHaToken(typed);
      setToken('');
      setHasToken(true);
      setUrl(base);
      if (base !== useApp.getState().settings.haUrl) setSettings({ haUrl: base });
      else deviceManager.remoteConfigChanged(); // same address, maybe a new token
      const names = devices.filter((d) => r.found.includes(d.deviceId)).map((d) => d.name);
      haptic.success();
      setMessage(
        names.length
          ? { tone: 'default', text: t('remote.ok', { version: r.haVersion, names: names.join(', ') }) }
          : { tone: 'warning', text: t('remote.okNone', { version: r.haVersion }) },
      );
    } catch (e) {
      haptic.error();
      const code = e instanceof HaError ? e.code : '';
      const why = e instanceof Error ? e.message : String(e); // code plus the platform's reason
      setMessage({
        tone: 'danger',
        text:
          code === 'auth_invalid'
            ? t('remote.authInvalid')
            : code === 'unreachable' || code === 'timeout' || code === 'closed'
              ? `${t('remote.unreachable')} (${why})`
              : t('remote.failed', { detail: why }),
      });
    } finally {
      setBusy(false);
    }
  };

  const turnOff = async () => {
    await deleteHaToken();
    setSettings({ haUrl: '' });
    setUrl('');
    setToken('');
    setHasToken(false);
    setMessage({ tone: 'default', text: t('remote.off') });
  };

  return (
    <Screen footer={<Button title={t('remote.testSave')} onPress={() => void testAndSave()} loading={busy} />}>
      <Text variant="body" color={c.textMuted}>
        {t('remote.intro')}
      </Text>
      {message ? <Notice tone={message.tone} text={message.text} /> : null}
      <Section>
        <View style={{ gap: space.md }}>
          <Field
            label={t('remote.url')}
            hint={t('remote.urlHint')}
            error={urlError}
            value={url}
            onChangeText={setUrl}
            placeholder="https://example.duckdns.org"
            autoCapitalize="none"
            autoCorrect={false}
            keyboardType="url"
            textContentType="URL"
          />
          <Field
            label={t('remote.token')}
            hint={hasToken ? t('remote.tokenSaved') : t('remote.tokenHint')}
            error={tokenError}
            value={token}
            onChangeText={setToken}
            secure
            autoCapitalize="none"
            autoCorrect={false}
            textContentType="password"
          />
        </View>
      </Section>
      {hasToken && !token ? (
        <Text variant="caption" color={c.textFaint}>
          {t('remote.tokenHint')}
        </Text>
      ) : null}
      <Notice icon="person-outline" text={t('remote.advice')} />
      <Notice icon="lock-closed-outline" text={t('remote.privacy')} />
      {haUrl || hasToken ? <Button title={t('remote.turnOff')} kind="danger" onPress={() => void turnOff()} /> : null}
    </Screen>
  );
}
