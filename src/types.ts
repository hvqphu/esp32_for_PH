export type AppId =
  | 'home'
  | 'aichat'
  | 'bms'
  | 'gps'
  | 'map'
  | 'weather'
  | 'media'
  | 'games'
  | 'ir'
  | 'radio'
  | 'camscan'
  | 'wall'
  | 'visualizer'
  | 'timer'
  | 'compass'
  | 'calculator'
  | 'upload'
  | 'settings';

export type Orientation = 'landscape' | 'portrait';

export interface SystemSettings {
  wifiEnabled: boolean;
  bluetoothEnabled: boolean;
  gpsEnabled: boolean;
  autoRotate: boolean;
  orientation: Orientation;
  brightness: number; // 10 - 100
  volume: number; // 0 - 100
  micGain: number; // 0 - 100
  sleepSec: number; // 0 = never
  city: string;
  soundFx: boolean;
}

export interface AlarmItem {
  id: string;
  hour: number;
  minute: number;
  enabled: boolean;
  daily: boolean;
  label?: string;
}

export interface RadioStation {
  name: string;
  url: string;
}

export interface VirtualFile {
  name: string;
  size: number;
  type: 'image' | 'audio' | 'ir' | 'log';
  uploadedAt: string;
}

export interface DeviceState {
  bootTitle: string;
  bootTag: string;
  bootLogoDataUrl: string | null;
  wallpaperDataUrl: string | null;
  radios: RadioStation[];
  files: VirtualFile[];
}

export interface RingEvent {
  title: string;
  subtitle: string;
}
