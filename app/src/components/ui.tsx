// Shared building blocks. Layout uses logical sides (start/end) so it mirrors
// correctly in Hebrew and Arabic.
import { Ionicons, MaterialCommunityIcons } from '@expo/vector-icons';
import { type ComponentProps, type ReactNode, useState } from 'react';
import {
  ActivityIndicator,
  I18nManager,
  Pressable,
  ScrollView,
  type StyleProp,
  StyleSheet,
  Switch,
  Text as RNText,
  TextInput,
  type TextInputProps,
  type TextStyle,
  View,
  type ViewStyle,
} from 'react-native';
import Animated, { useAnimatedStyle, useSharedValue, withSpring } from 'react-native-reanimated';
import { useSafeAreaInsets } from 'react-native-safe-area-context';

import { haptic } from '../lib/haptics';
import type { DeviceIcon } from '../state/store';
import { radius, space, type, useTheme } from '../theme';

type TextVariant = keyof typeof type;

export function Text({
  variant = 'body',
  color,
  style,
  children,
  center,
  numberOfLines,
  selectable,
}: {
  variant?: TextVariant;
  color?: string;
  style?: StyleProp<TextStyle>;
  children: ReactNode;
  center?: boolean;
  numberOfLines?: number;
  selectable?: boolean;
}) {
  const { c } = useTheme();
  return (
    <RNText
      numberOfLines={numberOfLines}
      selectable={selectable}
      style={[type[variant], { color: color ?? c.text, textAlign: center ? 'center' : 'auto', writingDirection: I18nManager.isRTL ? 'rtl' : 'ltr' }, style]}>
      {children}
    </RNText>
  );
}

export function Screen({
  children,
  scroll = true,
  padded = true,
  footer,
}: {
  children: ReactNode;
  scroll?: boolean;
  padded?: boolean;
  footer?: ReactNode;
}) {
  const { c } = useTheme();
  const insets = useSafeAreaInsets();
  const content = (
    <View style={[styles.screenInner, padded && { paddingHorizontal: space.lg }, { paddingBottom: footer ? space.lg : insets.bottom + space.xl }]}>
      {children}
    </View>
  );
  return (
    <View style={{ flex: 1, backgroundColor: c.bg }}>
      {scroll ? (
        <ScrollView contentInsetAdjustmentBehavior="automatic" keyboardShouldPersistTaps="handled" contentContainerStyle={{ flexGrow: 1 }}>
          {content}
        </ScrollView>
      ) : (
        content
      )}
      {footer ? (
        <View style={{ paddingHorizontal: space.lg, paddingTop: space.md, paddingBottom: insets.bottom + space.md, backgroundColor: c.bg, gap: space.sm }}>
          {footer}
        </View>
      ) : null}
    </View>
  );
}

export function Card({ children, style, onPress }: { children: ReactNode; style?: StyleProp<ViewStyle>; onPress?: () => void }) {
  const { c, dark } = useTheme();
  const scale = useSharedValue(1);
  const anim = useAnimatedStyle(() => ({ transform: [{ scale: scale.value }] }));
  const base = [
    styles.card,
    { backgroundColor: c.surface, borderColor: dark ? c.border : 'transparent' },
    !dark && styles.cardShadow,
    style,
  ];
  if (!onPress) return <View style={base}>{children}</View>;
  return (
    <Animated.View style={anim}>
      <Pressable
        accessibilityRole="button"
        onPressIn={() => (scale.value = withSpring(0.98, { damping: 20, stiffness: 400 }))}
        onPressOut={() => (scale.value = withSpring(1, { damping: 20, stiffness: 400 }))}
        onPress={() => {
          haptic.tap();
          onPress();
        }}
        style={base}>
        {children}
      </Pressable>
    </Animated.View>
  );
}

type ButtonKind = 'primary' | 'secondary' | 'ghost' | 'danger';

export function Button({
  title,
  onPress,
  kind = 'primary',
  icon,
  loading,
  disabled,
  style,
  compact,
}: {
  title: string;
  onPress: () => void;
  kind?: ButtonKind;
  icon?: ComponentProps<typeof Ionicons>['name'];
  loading?: boolean;
  disabled?: boolean;
  style?: StyleProp<ViewStyle>;
  compact?: boolean;
}) {
  const { c } = useTheme();
  const bg = { primary: c.accent, secondary: c.surfaceAlt, ghost: 'transparent', danger: c.dangerSoft }[kind];
  const fg = { primary: c.onAccent, secondary: c.text, ghost: c.accent, danger: c.danger }[kind];
  const scale = useSharedValue(1);
  const anim = useAnimatedStyle(() => ({ transform: [{ scale: scale.value }] }));
  const off = disabled || loading;
  return (
    <Animated.View style={[anim, style]}>
      <Pressable
        accessibilityRole="button"
        accessibilityState={{ disabled: !!off, busy: !!loading }}
        disabled={off}
        onPressIn={() => (scale.value = withSpring(0.97, { damping: 18, stiffness: 420 }))}
        onPressOut={() => (scale.value = withSpring(1, { damping: 18, stiffness: 420 }))}
        onPress={() => {
          haptic.press();
          onPress();
        }}
        style={[styles.button, compact && styles.buttonCompact, { backgroundColor: bg, opacity: disabled ? 0.45 : 1 }]}>
        {loading ? (
          <ActivityIndicator color={fg} />
        ) : (
          <>
            {icon ? <Ionicons name={icon} size={compact ? 16 : 19} color={fg} /> : null}
            <Text variant={compact ? 'caption' : 'bodyStrong'} color={fg}>
              {title}
            </Text>
          </>
        )}
      </Pressable>
    </Animated.View>
  );
}

export function IconButton({
  icon,
  onPress,
  label,
  tone = 'default',
  size = 44,
  active,
}: {
  icon: ComponentProps<typeof MaterialCommunityIcons>['name'];
  onPress: () => void;
  label: string;
  tone?: 'default' | 'accent' | 'danger';
  size?: number;
  active?: boolean;
}) {
  const { c } = useTheme();
  const scale = useSharedValue(1);
  const anim = useAnimatedStyle(() => ({ transform: [{ scale: scale.value }] }));
  const fg = active ? c.onAccent : tone === 'accent' ? c.accent : tone === 'danger' ? c.danger : c.text;
  const bg = active ? c.accent : tone === 'accent' ? c.accentSoft : tone === 'danger' ? c.dangerSoft : c.surfaceAlt;
  return (
    <Animated.View style={anim}>
      <Pressable
        accessibilityRole="button"
        accessibilityLabel={label}
        hitSlop={6}
        onPressIn={() => (scale.value = withSpring(0.9, { damping: 15, stiffness: 500 }))}
        onPressOut={() => (scale.value = withSpring(1, { damping: 15, stiffness: 500 }))}
        onPress={() => {
          haptic.press();
          onPress();
        }}
        style={{ width: size, height: size, borderRadius: size / 2, backgroundColor: bg, alignItems: 'center', justifyContent: 'center' }}>
        <MaterialCommunityIcons name={icon} size={size * 0.5} color={fg} />
      </Pressable>
    </Animated.View>
  );
}

export function Section({ title, children, action }: { title?: string; children: ReactNode; action?: ReactNode }) {
  const { c } = useTheme();
  return (
    <View style={{ marginTop: space.xl, gap: space.sm }}>
      {title || action ? (
        <View style={styles.rowBetween}>
          {title ? (
            <Text variant="overline" color={c.textMuted}>
              {title}
            </Text>
          ) : (
            <View />
          )}
          {action}
        </View>
      ) : null}
      {children}
    </View>
  );
}

export function Chevron({ color }: { color?: string }) {
  const { c } = useTheme();
  return <Ionicons name={I18nManager.isRTL ? 'chevron-back' : 'chevron-forward'} size={18} color={color ?? c.textFaint} />;
}

export function ListRow({
  title,
  subtitle,
  value,
  onPress,
  left,
  right,
  danger,
}: {
  title: string;
  subtitle?: string;
  value?: string;
  onPress?: () => void;
  left?: ReactNode;
  right?: ReactNode;
  danger?: boolean;
}) {
  const { c } = useTheme();
  const body = (
    <View style={styles.listRow}>
      {left}
      <View style={{ flex: 1, gap: 2 }}>
        <Text variant="body" color={danger ? c.danger : c.text}>
          {title}
        </Text>
        {subtitle ? (
          <Text variant="caption" color={c.textMuted}>
            {subtitle}
          </Text>
        ) : null}
      </View>
      {value ? (
        <Text variant="body" color={c.textMuted} numberOfLines={1} style={{ maxWidth: '50%' }}>
          {value}
        </Text>
      ) : null}
      {right ?? (onPress ? <Chevron /> : null)}
    </View>
  );
  if (!onPress) return body;
  return (
    <Pressable
      accessibilityRole="button"
      onPress={() => {
        haptic.tap();
        onPress();
      }}
      style={({ pressed }) => ({ opacity: pressed ? 0.6 : 1 })}>
      {body}
    </Pressable>
  );
}

export function Divider() {
  const { c } = useTheme();
  return <View style={{ height: StyleSheet.hairlineWidth, backgroundColor: c.border, marginStart: space.lg }} />;
}

export function Group({ children }: { children: ReactNode[] | ReactNode }) {
  const items = (Array.isArray(children) ? children : [children]).filter(Boolean);
  return (
    <Card style={{ padding: 0 }}>
      {items.map((child, i) => (
        <View key={i}>
          {i > 0 ? <Divider /> : null}
          {child}
        </View>
      ))}
    </Card>
  );
}

export function SwitchRow({ title, subtitle, value, onChange }: { title: string; subtitle?: string; value: boolean; onChange: (v: boolean) => void }) {
  const { c } = useTheme();
  return (
    <ListRow
      title={title}
      subtitle={subtitle}
      right={
        <Switch
          value={value}
          onValueChange={(v) => {
            haptic.tap();
            onChange(v);
          }}
          trackColor={{ true: c.accent, false: c.surfaceAlt }}
        />
      }
    />
  );
}

export function Field({
  label,
  hint,
  error,
  secure,
  ...props
}: TextInputProps & { label: string; hint?: string; error?: string | null; secure?: boolean }) {
  const { c } = useTheme();
  const [hidden, setHidden] = useState(true);
  return (
    <View style={{ gap: space.xs }}>
      <Text variant="caption" color={c.textMuted}>
        {label}
      </Text>
      <View style={[styles.field, { backgroundColor: c.surface, borderColor: error ? c.danger : c.border }]}>
        <TextInput
          placeholderTextColor={c.textFaint}
          secureTextEntry={secure && hidden}
          style={[type.body, { flex: 1, color: c.text, textAlign: I18nManager.isRTL ? 'right' : 'left', paddingVertical: 12 }]}
          {...props}
        />
        {secure ? (
          <Pressable accessibilityRole="button" accessibilityLabel={hidden ? 'show' : 'hide'} hitSlop={8} onPress={() => setHidden(!hidden)}>
            <Ionicons name={hidden ? 'eye-outline' : 'eye-off-outline'} size={20} color={c.textMuted} />
          </Pressable>
        ) : null}
      </View>
      {error ? (
        <Text variant="caption" color={c.danger}>
          {error}
        </Text>
      ) : hint ? (
        <Text variant="caption" color={c.textFaint}>
          {hint}
        </Text>
      ) : null}
    </View>
  );
}

export function Segmented<T extends string>({ options, value, onChange }: { options: { value: T; label: string }[]; value: T; onChange: (v: T) => void }) {
  const { c } = useTheme();
  return (
    <View style={[styles.segmented, { backgroundColor: c.surfaceAlt }]}>
      {options.map((o) => {
        const on = o.value === value;
        return (
          <Pressable
            key={o.value}
            accessibilityRole="button"
            accessibilityState={{ selected: on }}
            onPress={() => {
              haptic.tap();
              onChange(o.value);
            }}
            style={[styles.segment, on && { backgroundColor: c.surface }, on && styles.cardShadow]}>
            <Text variant="caption" color={on ? c.text : c.textMuted}>
              {o.label}
            </Text>
          </Pressable>
        );
      })}
    </View>
  );
}

export function StatusDot({ status }: { status: 'online' | 'offline' | 'connecting' | 'idle' | 'unauthorized' }) {
  const { c } = useTheme();
  const color = { online: c.success, offline: c.textFaint, connecting: c.warning, idle: c.textFaint, unauthorized: c.danger }[status];
  return <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: color }} />;
}

export function Pill({ text, tone = 'default' }: { text: string; tone?: 'default' | 'accent' | 'danger' | 'success' }) {
  const { c } = useTheme();
  const fg = { default: c.textMuted, accent: c.accent, danger: c.danger, success: c.success }[tone];
  const bg = { default: c.surfaceAlt, accent: c.accentSoft, danger: c.dangerSoft, success: c.surfaceAlt }[tone];
  return (
    <View style={{ paddingHorizontal: 10, paddingVertical: 4, borderRadius: radius.pill, backgroundColor: bg, alignSelf: 'flex-start' }}>
      <Text variant="caption" color={fg}>
        {text}
      </Text>
    </View>
  );
}

export function Notice({ text, tone = 'default', icon = 'information-circle-outline' }: { text: string; tone?: 'default' | 'warning' | 'danger'; icon?: ComponentProps<typeof Ionicons>['name'] }) {
  const { c } = useTheme();
  const fg = tone === 'danger' ? c.danger : tone === 'warning' ? c.warning : c.textMuted;
  const bg = tone === 'danger' ? c.dangerSoft : c.surfaceAlt;
  return (
    <View style={[styles.notice, { backgroundColor: bg }]}>
      <Ionicons name={icon} size={18} color={fg} />
      <Text variant="caption" color={tone === 'default' ? c.textMuted : fg} style={{ flex: 1 }}>
        {text}
      </Text>
    </View>
  );
}

export function EmptyState({ icon, title, body, action }: { icon: ComponentProps<typeof MaterialCommunityIcons>['name']; title: string; body: string; action?: ReactNode }) {
  const { c } = useTheme();
  return (
    <View style={{ alignItems: 'center', paddingVertical: space.xxl, gap: space.md }}>
      <View style={{ width: 72, height: 72, borderRadius: 36, backgroundColor: c.accentSoft, alignItems: 'center', justifyContent: 'center' }}>
        <MaterialCommunityIcons name={icon} size={34} color={c.accent} />
      </View>
      <Text variant="heading" center>
        {title}
      </Text>
      <Text variant="body" color={c.textMuted} center style={{ maxWidth: 320 }}>
        {body}
      </Text>
      {action}
    </View>
  );
}

export const DEVICE_ICONS: Record<DeviceIcon, ComponentProps<typeof MaterialCommunityIcons>['name']> = {
  blinds: 'blinds',
  window: 'window-closed-variant',
  door: 'door-sliding',
  sun: 'white-balance-sunny',
  home: 'home-outline',
  bed: 'bed-outline',
  sofa: 'sofa-outline',
  kitchen: 'silverware-fork-knife',
};

export function IconPicker({ value, onChange }: { value: DeviceIcon; onChange: (v: DeviceIcon) => void }) {
  const { c } = useTheme();
  return (
    <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: space.sm }}>
      {(Object.keys(DEVICE_ICONS) as DeviceIcon[]).map((k) => {
        const on = k === value;
        return (
          <Pressable
            key={k}
            accessibilityRole="button"
            accessibilityLabel={k}
            accessibilityState={{ selected: on }}
            onPress={() => {
              haptic.tap();
              onChange(k);
            }}
            style={{ width: 52, height: 52, borderRadius: radius.md, alignItems: 'center', justifyContent: 'center', backgroundColor: on ? c.accent : c.surfaceAlt }}>
            <MaterialCommunityIcons name={DEVICE_ICONS[k]} size={24} color={on ? c.onAccent : c.text} />
          </Pressable>
        );
      })}
    </View>
  );
}

const styles = StyleSheet.create({
  screenInner: { flex: 1, paddingTop: space.sm },
  card: { borderRadius: radius.lg, padding: space.lg, borderWidth: StyleSheet.hairlineWidth },
  cardShadow: { shadowColor: '#000', shadowOpacity: 0.06, shadowRadius: 12, shadowOffset: { width: 0, height: 4 }, elevation: 2 },
  button: { minHeight: 52, borderRadius: radius.md, paddingHorizontal: space.lg, flexDirection: 'row', alignItems: 'center', justifyContent: 'center', gap: space.sm },
  buttonCompact: { minHeight: 36, paddingHorizontal: space.md, borderRadius: radius.sm },
  rowBetween: { flexDirection: 'row', alignItems: 'center', justifyContent: 'space-between' },
  listRow: { flexDirection: 'row', alignItems: 'center', gap: space.md, paddingHorizontal: space.lg, paddingVertical: 14, minHeight: 52 },
  field: { flexDirection: 'row', alignItems: 'center', borderRadius: radius.md, borderWidth: 1, paddingHorizontal: space.md, gap: space.sm },
  segmented: { flexDirection: 'row', borderRadius: radius.md, padding: 3 },
  segment: { flex: 1, alignItems: 'center', paddingVertical: 9, borderRadius: radius.sm },
  notice: { flexDirection: 'row', gap: space.sm, padding: space.md, borderRadius: radius.md, alignItems: 'flex-start' },
});
