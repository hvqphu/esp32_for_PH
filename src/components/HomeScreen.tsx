import React, { useState } from 'react';
import {
  BatteryCharging,
  Bell,
  Calculator,
  CloudSun,
  Compass,
  Gamepad2,
  MapPin,
  Radio,
  Settings,
  Sparkles,
  Upload,
  FolderOpen,
  Cpu,
  Wifi,
  Eye,
  AudioLines,
  Map as MapIcon,
} from 'lucide-react';
import { AppId } from '../types';

interface HomeScreenProps {
  wallpaperDataUrl: string | null;
  portrait: boolean;
  onOpenApp: (id: AppId) => void;
  onSleep: () => void;
}

interface HomeIconDef {
  id: AppId;
  name: string;
  color: string;
  Icon: React.FC<{ className?: string }>;
  fullWeb?: boolean;
}

export const HOME_ICONS: HomeIconDef[] = [
  { id: 'bms', name: 'BMS pin', color: '#2EA043', Icon: BatteryCharging, fullWeb: true },
  { id: 'weather', name: 'Thời tiết', color: '#58A6FF', Icon: CloudSun, fullWeb: true },
  { id: 'timer', name: 'Đồng hồ', color: '#1F6FEB', Icon: Bell, fullWeb: true },
  { id: 'games', name: 'Giải trí', color: '#DA3633', Icon: Gamepad2, fullWeb: true },
  { id: 'calculator', name: 'Máy tính', color: '#238636', Icon: Calculator, fullWeb: true },
  { id: 'compass', name: 'MPU', color: '#3FB950', Icon: Compass, fullWeb: true },
  { id: 'radio', name: 'Radio', color: '#E5534B', Icon: Radio, fullWeb: true },
  { id: 'visualizer', name: 'Nhảy nhạc', color: '#BF8700', Icon: AudioLines, fullWeb: true },
  { id: 'upload', name: 'Tải lên', color: '#0E8A7D', Icon: Upload, fullWeb: true },
  { id: 'settings', name: 'Cài đặt', color: '#6E7681', Icon: Settings, fullWeb: true },
  { id: 'gps', name: 'GPS', color: '#1F6FEB', Icon: MapPin },
  { id: 'map', name: 'Bản đồ', color: '#0E8A7D', Icon: MapIcon },
  { id: 'aichat', name: 'AI Chat', color: '#A371F7', Icon: Sparkles },
  { id: 'media', name: 'Media', color: '#8957E5', Icon: FolderOpen },
  { id: 'ir', name: 'Hồng ngoại', color: '#D29922', Icon: Eye },
  { id: 'camscan', name: 'WiFi power', color: '#F85149', Icon: Wifi },
  { id: 'wall', name: 'Xuyên tường', color: '#2EA8A8', Icon: Cpu },
];

export const HomeScreen: React.FC<HomeScreenProps> = ({
  wallpaperDataUrl,
  portrait,
  onOpenApp,
  onSleep,
}) => {
  const [drawerOpen, setDrawerOpen] = useState(true);

  return (
    <div
      onDoubleClick={onSleep}
      className="relative w-full h-full bg-[#0D1117] overflow-hidden select-none"
    >
      {/* Wallpaper or subtle default ambient background */}
      {wallpaperDataUrl ? (
        <img
          src={wallpaperDataUrl}
          alt="Wallpaper"
          className="absolute inset-0 w-full h-full object-cover pointer-events-none"
        />
      ) : (
        <div className="absolute inset-0 bg-gradient-to-br from-[#0D1117] via-[#111927] to-[#0A1628] pointer-events-none">
          <div className="absolute top-14 left-1/2 -translate-x-1/2 text-center opacity-45">
            <div className="text-[12px] tracking-[0.2em] text-[#8B949E] uppercase">ESP32-S3 · 3.5&quot; 320×480</div>
            <div className="text-[10px] text-[#6E7681] mt-1">Chạm 2 lần để ngủ · Cảm ứng điện dung</div>
          </div>
        </div>
      )}

      {/* Bottom App Drawer (adapted for 480x320 landscape & 320x480 portrait) */}
      <div
        className="absolute left-0 right-0 bottom-0 bg-black/60 backdrop-blur-xs rounded-t-[14px] transition-all duration-200 z-20"
        style={{
          height: drawerOpen ? (portrait ? 228 : 100) : 24,
        }}
      >
        {/* Handle bar */}
        <div
          onClick={() => setDrawerOpen((v) => !v)}
          className="h-[24px] w-full flex items-center justify-center cursor-pointer"
          title={drawerOpen ? 'Đóng ngăn kéo' : 'Mở ngăn kéo'}
        >
          <div className="w-[46px] h-[4px] bg-[#C9D1D9]/80 rounded-full" />
        </div>

        {/* App Icons */}
        {drawerOpen && (
          <div
            className={
              portrait
                ? 'px-2.5 pb-2 h-[202px] overflow-y-auto no-scrollbar grid grid-cols-4 gap-x-1.5 gap-y-2.5'
                : 'px-3 pb-2 h-[76px] overflow-x-auto no-scrollbar flex items-start gap-2.5'
            }
          >
            {HOME_ICONS.map(({ id, name, color, Icon }) => (
              <button
                key={id}
                onClick={() => onOpenApp(id)}
                className="shrink-0 w-[68px] h-[64px] flex flex-col items-center justify-start group cursor-pointer"
              >
                <div
                  className="w-[46px] h-[46px] rounded-[12px] flex items-center justify-center text-white shadow-md group-hover:scale-105 group-active:scale-95 transition-transform"
                  style={{ backgroundColor: color }}
                >
                  <Icon className="w-5 h-5" />
                </div>
                <span className="text-[11px] text-white mt-[3px] leading-tight truncate w-full text-center">
                  {name}
                </span>
              </button>
            ))}
          </div>
        )}
      </div>
    </div>
  );
};
