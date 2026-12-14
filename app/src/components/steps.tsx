import { useEffect } from 'react';
import { type StyleProp, View, type ViewStyle } from 'react-native';
import Animated, {
  Easing,
  useAnimatedProps,
  useAnimatedStyle,
  useSharedValue,
  withDelay,
  withRepeat,
  withSequence,
  withTiming,
} from 'react-native-reanimated';
import Svg, { Circle } from 'react-native-svg';

import { radius, space, useTheme } from '../theme';
import { Card, Text } from './ui';

const AnimatedCircle = Animated.createAnimatedComponent(Circle);

// Illustration of the gesture: both STOP buttons held while a ring fills for 5 s
// (EZ) or 10 s (AP), then the status light shows that mode's colour.
function HoldVisual({ mode }: { mode: 'ez' | 'ap' }) {
  const { c } = useTheme();
  const holdMs = mode === 'ez' ? 5000 : 10000;
  const progress = useSharedValue(0);
  const led = useSharedValue(0);
  useEffect(() => {
    progress.value = withRepeat(
      withSequence(withTiming(1, { duration: holdMs, easing: Easing.linear }), withDelay(1800, withTiming(0, { duration: 0 }))),
      -1,
    );
    led.value = withRepeat(
      withSequence(withTiming(0, { duration: holdMs }), withRepeat(withSequence(withTiming(1, { duration: 120 }), withTiming(0.15, { duration: 120 })), 7), withTiming(0, { duration: 0 })),
      -1,
    );
  }, [holdMs, progress, led]);
  const R = 40;
  const C = 2 * Math.PI * R;
  const ringProps = useAnimatedProps(() => ({ strokeDashoffset: C * (1 - progress.value) }));
  const ledStyle = useAnimatedStyle(() => ({ opacity: 0.25 + 0.75 * led.value }));
  const ledColor = mode === 'ez' ? '#38D6E8' : '#3B7BFF';
  const pressed = useAnimatedStyle(() => ({ transform: [{ scale: progress.value > 0 && progress.value < 1 ? 0.94 : 1 }] }));
  return (
    <View style={{ alignItems: 'center', justifyContent: 'center', paddingVertical: space.lg, flexDirection: 'row', gap: space.xl }}>
      <Animated.View style={[{ width: 64, height: 44, borderRadius: radius.sm, backgroundColor: c.danger, alignItems: 'center', justifyContent: 'center' }, pressed]}>
        <Text variant="caption" color="#fff">STOP</Text>
      </Animated.View>
      <View style={{ width: 100, height: 100, alignItems: 'center', justifyContent: 'center' }}>
        <Svg width={100} height={100} style={{ position: 'absolute', transform: [{ rotate: '-90deg' }] }}>
          <Circle cx={50} cy={50} r={R} stroke={c.surfaceAlt} strokeWidth={6} fill="none" />
          <AnimatedCircle cx={50} cy={50} r={R} stroke={c.accent} strokeWidth={6} fill="none" strokeLinecap="round" strokeDasharray={`${C} ${C}`} animatedProps={ringProps} />
        </Svg>
        <Animated.View style={[{ width: 22, height: 22, borderRadius: 11, backgroundColor: ledColor }, ledStyle]} />
        <Text variant="caption" color={c.textMuted} style={{ position: 'absolute', bottom: -18 }}>
          {holdMs / 1000} s
        </Text>
      </View>
      <Animated.View style={[{ width: 64, height: 44, borderRadius: radius.sm, backgroundColor: c.danger, alignItems: 'center', justifyContent: 'center' }, pressed]}>
        <Text variant="caption" color="#fff">STOP</Text>
      </Animated.View>
    </View>
  );
}

export function Steps({ items, emphasize, visual, style }: { items: string[]; emphasize?: number; visual?: 'ez' | 'ap'; style?: StyleProp<ViewStyle> }) {
  const { c } = useTheme();
  return (
    <View style={[{ gap: space.md, marginBottom: space.lg }, style]}>
      {visual ? (
        <Card>
          <HoldVisual mode={visual} />
        </Card>
      ) : null}
      {items.map((text, i) => {
        const strong = i === emphasize;
        return (
          <View key={i} style={{ flexDirection: 'row', gap: space.md, alignItems: 'flex-start' }}>
            <View style={{ width: 28, height: 28, borderRadius: 14, backgroundColor: strong ? c.accent : c.surfaceAlt, alignItems: 'center', justifyContent: 'center' }}>
              <Text variant="caption" color={strong ? c.onAccent : c.textMuted}>
                {i + 1}
              </Text>
            </View>
            <Text variant={strong ? 'bodyStrong' : 'body'} style={{ flex: 1, paddingTop: 3 }}>
              {text}
            </Text>
          </View>
        );
      })}
    </View>
  );
}
