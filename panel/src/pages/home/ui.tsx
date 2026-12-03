// Shared building blocks of the EB3A page (Tuya app and ESP32 page).
import React, { useState } from 'react';
import { Text, View } from '@ray-js/ray';
import { Circle, Icon } from '@ray-js/smart-ui';
import styles from './index.module.less';

const GREEN = '#1d9e75';
const ORANGE = '#ef9f27';
const RED = '#e24b4a';

/** Battery colour used everywhere: red below 20 %, orange below 50 %, green above. */
export const ringColor = (p: number) => (p < 20 ? RED : p < 50 ? ORANGE : GREEN);

/** The battery ring (Home gauge, schedule battery level and battery guard): one element, one look. */
export function BatteryRing({ percent }: { percent: number }) {
  return (
    <Circle
      percent={percent}
      size={180}
      trackWidth={14}
      mode="angle2"
      round
      fillColor={ringColor(percent)}
      trackColor="rgba(128,128,128,0.22)"
      maskColor="rgba(0,0,0,0)"
    />
  );
}
const cx2 = (...c: (string | false | undefined)[]) => c.filter(Boolean).join(' ');
const MUTED = 'var(--app-B1-N3, #9a9aa1)';
const BLUE = '#007aff';

/**
 * Card header used everywhere (Device folds, schedule steps, schedule groups): icon + title on the
 * left, whatever `children` is on the right (summary and arrow, or a + button).
 */
export function CardHead(props: { icon: string; iconColor?: string; title: string; onClick?: () => void; dim?: boolean; children?: React.ReactNode }) {
  return (
    <View className={styles.foldRow} style={props.dim ? { opacity: 0.35 } : undefined} onClick={props.onClick}>
      <View className={styles.foldLeft}>
        <Icon name={props.icon} size="44rpx" color={props.iconColor || BLUE} />
        <Text className={styles.foldName}>{props.title}</Text>
      </View>
      <View className={styles.foldLeft} style={{ minWidth: 0, marginLeft: '16rpx' }}>
        {props.children}
      </View>
    </View>
  );
}

/**
 * Info tile used everywhere: a top label (always), one or more values in bold, an optional note
 * underneath. Width and height come from where it sits (`style`).
 */
export function InfoTile(props: { label: string; values: React.ReactNode[]; note?: string; style?: any }) {
  return (
    <View className={styles.tile} style={props.style}>
      <Text className={styles.hint}>{props.label}</Text>
      {props.values.map((v, i) => (
        <Text key={i} className={styles.fw}>
          {v}
        </Text>
      ))}
      {props.note ? <Text className={styles.hint}>{props.note}</Text> : null}
    </View>
  );
}

/** dBm -> 0..3 bars and a word, same thresholds as the old dashboard */
export function signal(dbm?: number) {
  if (dbm == null || !dbm) return { bars: 0, word: '' };
  if (dbm >= -55) return { bars: 3, word: 'Excellent' };
  if (dbm >= -67) return { bars: 3, word: 'Good' };
  if (dbm >= -75) return { bars: 2, word: 'Fair' };
  return { bars: 1, word: 'Weak' };
}

/** Three little signal bars; filled ones in `color`. */
export function Bars({ level, color }: { level: number; color: string }) {
  return (
    <View className={styles.bars}>
      {[1, 2, 3].map(i => (
        <View key={i} className={styles.bar} style={{ height: `${8 + i * 7}rpx`, backgroundColor: i <= level ? color : undefined }} />
      ))}
    </View>
  );
}

/** One-line card that opens to show details (like other Tuya device pages). */
export function Fold(props: {
  icon: string;
  iconColor: string;
  title: string;
  level?: number; // 0..3 signal bars
  summary?: string; // e.g. "-18 dBm · Excellent" or "On · 4 h"
  ok?: boolean; // summary green (true) / red (false); neutral when undefined
  children: React.ReactNode;
}) {
  const [open, setOpen] = useState(false);
  return (
    <View className={styles.card}>
      <CardHead icon={props.icon} iconColor={props.iconColor} title={props.title} onClick={() => setOpen(o => !o)}>
          {props.level ? <Bars level={props.level} color={props.ok ? GREEN : MUTED} /> : null}
          {props.summary && props.level ? (
            // signal cards: bars | dBm | quality in fixed columns, so the rows line up under each other
            <View className={cx2(styles.sigCols, props.ok ? styles.okTxt : styles.badTxt)}>
              <Text className={styles.sigDbm}>{props.summary.split(' · ')[0]}</Text>
              <Text className={styles.sigWord}>{props.summary.split(' · ')[1] || ''}</Text>
            </View>
          ) : props.summary ? (
            <Text className={props.ok == null ? styles.foldSum : props.ok ? styles.okTxt : styles.badTxt}>{props.summary}</Text>
          ) : null}
          <Text className={styles.chev}>{open ? '▴' : '▾'}</Text>
      </CardHead>
      {open ? <View className={styles.foldBody}>{props.children}</View> : null}
    </View>
  );
}

