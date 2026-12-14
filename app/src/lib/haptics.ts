import * as Haptics from 'expo-haptics';

import { useApp } from '../state/store';

const enabled = () => useApp.getState().settings.haptics;

export const haptic = {
  tap: () => enabled() && void Haptics.selectionAsync().catch(() => undefined),
  press: () => enabled() && void Haptics.impactAsync(Haptics.ImpactFeedbackStyle.Medium).catch(() => undefined),
  success: () => enabled() && void Haptics.notificationAsync(Haptics.NotificationFeedbackType.Success).catch(() => undefined),
  warning: () => enabled() && void Haptics.notificationAsync(Haptics.NotificationFeedbackType.Warning).catch(() => undefined),
  error: () => enabled() && void Haptics.notificationAsync(Haptics.NotificationFeedbackType.Error).catch(() => undefined),
};
