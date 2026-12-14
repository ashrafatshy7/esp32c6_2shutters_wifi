// Pairing Progress: runs the selected flow and shows each stage as the device
// (or the phone's OS) confirms it. Nothing advances on a timer.
import { Ionicons } from '@expo/vector-icons';
import { router } from 'expo-router';
import { useEffect, useRef, useState } from 'react';
import { useTranslation } from 'react-i18next';
import { ActivityIndicator, Platform, View } from 'react-native';
import Animated, { FadeIn, ZoomIn } from 'react-native-reanimated';

import { Button, Card, Notice, Screen, Text } from '../../components/ui';
import { apSsidFor, derivePairingSecrets } from '../../lib/crypto/pairing';
import { randomHex } from '../../lib/crypto/random';
import { haptic } from '../../lib/haptics';
import { realDeps } from '../../lib/provisioning/adapters';
import {
  AP_STAGES,
  CLAIM_STAGES,
  EZ_STAGES,
  FlowError,
  type FlowParams,
  type FlowResult,
  nextStep,
  runAp,
  runClaimOnly,
  runEz,
  type Stage,
  type StageEvent,
} from '../../lib/provisioning/flow';
import { CLIENT_NAME_BYTES, cleanName, DEVICE_NAME_BYTES } from '../../lib/text';
import { usePairing } from '../../state/pairing';
import { getClientId, saveDeviceKey } from '../../state/secure';
import { useApp } from '../../state/store';
import { radius, space, useTheme } from '../../theme';

type StageStatus = 'pending' | 'active' | 'done' | 'failed';

// One pairing at a time: starting a run cancels any run still in flight
// (retry, or the screen mounted twice), so two attempts never overlap.
let current: AbortController | null = null;

export default function Progress() {
  const { c } = useTheme();
  const { t } = useTranslation();
  const method = usePairing((s) => s.method);
  const info = usePairing((s) => s.info);
  const network = usePairing((s) => s.network);
  const host = usePairing((s) => s.host);
  const setMethod = usePairing((s) => s.setMethod);
  const fallbackPref = useApp((s) => s.settings.ezFallbackToAp);
  const stages: Stage[] = method === 'ap' ? AP_STAGES : method === 'claim' ? CLAIM_STAGES : EZ_STAGES;
  const [status, setStatus] = useState<Partial<Record<Stage, StageStatus>>>({});
  const [failure, setFailure] = useState<FlowError | null>(null);
  const [run, setRun] = useState(0);
  const [activeSince, setActiveSince] = useState<number>(Date.now());
  const [now, setNow] = useState(Date.now());
  const abort = useRef<AbortController | null>(null);

  useEffect(() => {
    const timer = setInterval(() => setNow(Date.now()), 1000);
    return () => clearInterval(timer);
  }, []);

  useEffect(() => {
    if (!info || !method || (method !== 'claim' && !network)) {
      router.back();
      return;
    }
    current?.abort();
    const ac = new AbortController();
    current = ac;
    abort.current = ac;
    setFailure(null);
    setStatus({});
    const emit = (e: StageEvent) => {
      if (ac.signal.aborted) return;
      setStatus((s) => ({ ...s, [e.stage]: e.status }));
      if (e.status === 'active') setActiveSince(Date.now());
      if (e.status === 'done') haptic.tap();
    };
    (async () => {
      const app = useApp.getState();
      const params: FlowParams = {
        deviceId: info.deviceId,
        secrets: derivePairingSecrets(info.setupCode, info.deviceId),
        apSsid: apSsidFor(info.deviceId),
        network: network ?? { ssid: '', password: '' },
        clientId: await getClientId(),
        clientName: cleanName(app.settings.clientName || (Platform.OS === 'ios' ? 'iPhone' : 'Android'), CLIENT_NAME_BYTES),
        sessionHex: randomHex(16),
      };
      const hints = host ? [host] : app.devices[info.deviceId]?.host ? [app.devices[info.deviceId].host] : [];
      const result: FlowResult =
        method === 'ap'
          ? await runAp(params, realDeps, emit, ac.signal)
          : method === 'claim'
            ? await runClaimOnly(params, realDeps, emit, ac.signal, hints)
            : await runEz(params, realDeps, emit, ac.signal);
      await saveDeviceKey(info.deviceId, result.clientKey);
      const prev = app.devices[info.deviceId];
      app.upsertDevice({
        deviceId: info.deviceId,
        name: cleanName(result.state?.name || result.info.name || info.deviceId, DEVICE_NAME_BYTES),
        type: result.info.deviceType,
        model: result.info.model,
        firmware: result.info.firmwareVersion,
        capabilities: result.info.capabilities,
        channels: result.info.channels,
        positionEstimated: result.info.positionEstimated,
        host: result.host,
        roomId: prev?.roomId ?? null,
        icon: prev?.icon ?? 'blinds',
        favorite: prev?.favorite ?? true,
        addedAt: prev?.addedAt ?? Date.now(),
      });
      if (result.state) app.setLive(info.deviceId, result.state);
      haptic.success();
      usePairing.getState().finish(result);
      router.replace('/add/done');
    })()
      .catch((e) => {
        if (ac.signal.aborted) return;
        haptic.error();
        setFailure(e instanceof FlowError ? e : new FlowError('claim_failed', 'claim', String(e)));
      })
      .finally(() => {
        if (current === ac) current = null;
      });
    return () => {
      ac.abort();
    };
    // `run` restarts the flow (retry).
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [run]);

  const cancel = () => {
    abort.current?.abort();
    usePairing.getState().reset();
    router.dismissAll();
  };

  const step = failure ? nextStep(failure.code, method === 'ap' ? 'ap' : 'ez') : 'none';

  return (
    <Screen
      footer={
        failure ? (
          <>
            {step === 'fallbackToAp' && method === 'ez' ? (
              <Button
                title={t('progress.tryAp')}
                icon="swap-horizontal"
                kind={fallbackPref ? 'primary' : 'secondary'}
                onPress={() => {
                  setMethod('ap');
                  router.replace('/add/ap');
                }}
              />
            ) : null}
            {step === 'retryPassword' ? (
              <Button title={t('progress.changePassword')} icon="key-outline" onPress={() => router.replace({ pathname: '/add/wifi', params: { next: method === 'ap' ? 'ap' : 'ez' } })} />
            ) : null}
            {step === 'checkCode' ? (
              <Button
                title={t('progress.rescan')}
                icon="keypad-outline"
                onPress={() => {
                  usePairing.setState({ info: null });
                  router.dismissTo('/add');
                }}
              />
            ) : null}
            <Button
              title={step === 'repeatGesture' ? t('progress.repeatGesture') : t('common.retry')}
              kind={step === 'retry' || step === 'repeatGesture' || step === 'joinManually' ? 'primary' : 'secondary'}
              icon="refresh"
              onPress={() => setRun((r) => r + 1)}
            />
            <Button title={t('progress.cancel')} kind="ghost" onPress={cancel} />
          </>
        ) : (
          <Button title={t('progress.cancel')} kind="ghost" onPress={cancel} />
        )
      }>
      <Text variant="title">{failure ? t('progress.failed') : t('progress.title')}</Text>
      <Card style={{ marginTop: space.xl, gap: space.lg }}>
        {stages.map((s) => {
          const st: StageStatus = status[s] ?? 'pending';
          return (
            <View key={s} style={{ flexDirection: 'row', alignItems: 'center', gap: space.md }}>
              <View style={{ width: 28, height: 28, alignItems: 'center', justifyContent: 'center' }}>
                {st === 'active' ? (
                  <ActivityIndicator color={c.accent} />
                ) : st === 'done' ? (
                  <Animated.View entering={ZoomIn.springify()} style={{ width: 24, height: 24, borderRadius: 12, backgroundColor: c.success, alignItems: 'center', justifyContent: 'center' }}>
                    <Ionicons name="checkmark" size={16} color="#fff" />
                  </Animated.View>
                ) : st === 'failed' ? (
                  <Animated.View entering={ZoomIn.springify()} style={{ width: 24, height: 24, borderRadius: 12, backgroundColor: c.danger, alignItems: 'center', justifyContent: 'center' }}>
                    <Ionicons name="close" size={16} color="#fff" />
                  </Animated.View>
                ) : (
                  <View style={{ width: 20, height: 20, borderRadius: 10, borderWidth: 2, borderColor: c.border }} />
                )}
              </View>
              <Text variant={st === 'active' ? 'bodyStrong' : 'body'} color={st === 'pending' ? c.textFaint : c.text} style={{ flex: 1 }}>
                {t(`progress.stages.${s}`)}
              </Text>
              {st === 'active' ? (
                <Text variant="caption" color={c.textMuted}>
                  {Math.max(0, Math.floor((now - activeSince) / 1000))} s
                </Text>
              ) : null}
            </View>
          );
        })}
      </Card>
      {failure ? (
        <Animated.View entering={FadeIn} style={{ marginTop: space.lg, gap: space.sm }}>
          <Notice tone="danger" icon="alert-circle-outline" text={t(`progress.errors.${failure.code}`)} />
          {step === 'fallbackToAp' && method === 'ez' ? <Notice text={t('progress.tryApBody')} /> : null}
          {step === 'joinManually' && info ? (
            <Card style={{ gap: space.sm }}>
              <Text variant="body">{t('progress.manualJoin')}</Text>
              <Text variant="caption" color={c.textMuted}>{t('progress.manualNetwork')}</Text>
              <Text variant="bodyStrong" selectable>{apSsidFor(info.deviceId)}</Text>
              <Text variant="caption" color={c.textMuted}>{t('progress.manualPassword')}</Text>
              <Text variant="bodyStrong" selectable style={{ fontVariant: ['tabular-nums'], letterSpacing: 1 }}>
                {derivePairingSecrets(info.setupCode, info.deviceId).apPassword}
              </Text>
            </Card>
          ) : null}
        </Animated.View>
      ) : null}
      <View style={{ height: space.lg, borderRadius: radius.md }} />
    </Screen>
  );
}
