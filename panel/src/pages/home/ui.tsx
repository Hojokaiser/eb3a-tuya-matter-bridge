// Shared building blocks of the EB3A page (Tuya app and ESP32 page).
import React, { useState } from 'react';
import { Text, View } from '@ray-js/ray';
import { Icon } from '@ray-js/smart-ui';
import styles from './index.module.less';

const GREEN = '#1d9e75';
const cx2 = (...c: (string | false | undefined)[]) => c.filter(Boolean).join(' ');
const MUTED = 'var(--app-B1-N3, #9a9aa1)';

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
      <View className={styles.foldRow} onClick={() => setOpen(o => !o)}>
        <View className={styles.foldLeft}>
          <Icon name={props.icon} size="44rpx" color={props.iconColor} />
          <Text className={styles.foldName}>{props.title}</Text>
        </View>
        {/* summary stays on the header line: bars + "-18 dBm · Excellent" */}
        <View className={styles.foldLeft}>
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
        </View>
      </View>
      {open ? <View className={styles.foldBody}>{props.children}</View> : null}
    </View>
  );
}

