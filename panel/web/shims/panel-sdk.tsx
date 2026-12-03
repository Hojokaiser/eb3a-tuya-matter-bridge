// Browser stand-in for '@ray-js/panel-sdk' hooks, fed by the ESP32 (/api/state).
import { useEffect, useReducer } from 'react';
import { getState, reachable, subscribe, toProps } from './data';

function useTick() {
  const [, force] = useReducer((x: number) => x + 1, 0);
  useEffect(() => {
    const off = subscribe(force);
    return () => {
      off();
    };
  }, []);
}

export function useProps<T>(selector: (p: Record<string, any>) => T): T {
  useTick();
  return selector(toProps(getState()));
}

export function useActions() {
  return {} as Record<string, any>;
}

export function useDevice<T>(selector: (d: { devInfo: Record<string, any> }) => T): T {
  useTick();
  const s = getState();
  return selector({
    devInfo: {
      devId: 'esp32',
      name: s?.model ? `BLUETTI ${s.model}` : 'BLUETTI EB3A',
      isOnline: reachable(),
      serial: s?.serial,
    },
  });
}
