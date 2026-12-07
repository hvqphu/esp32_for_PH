import React, { useEffect, useState } from 'react';
import { Wifi, Bluetooth, Navigation, RefreshCw, Power, Sun, Volume2 } from 'lucide-react';
import { SystemSettings } from '../types';

interface StatusBarProps {
  settings: SystemSettings;
  onUpdateSettings: (patch: Partial<SystemSettings>) => void;
  onSleepNow: () => void;
  portrait: boolean;
}

const WD = ['CN', 'T2', 'T3', 'T4', 'T5', 'T6', 'T7'];

export const StatusBar: React.FC<StatusBarProps> = ({
  settings,
  onUpdateSettings,
  onSleepNow,
  portrait,
}) => {
  const [now, setNow] = useState(() => new Date());
  const [panelOpen, setPanelOpen] = useState(false);
  const [batteryPct, setBatteryPct] = useState<number>(88);

  useEffect(() => {
    const t = window.setInterval(() => setNow(new Date()), 1000);
    return () => window.clearInterval(t);
  }, []);

  useEffect(() => {
    const nav = navigator as Navigator & { getBattery?: () => Promise<{ level: number }> };
    if (nav.getBattery) {
      nav
        .getBattery()
        .then((b) => setBatteryPct(Math.round(b.level * 100)))
        .catch(() => {});
    }
  }, []);

  const hh = now.getHours();
  const mm = String(now.getMinutes()).padStart(2, '0');
  const dd = String(now.getDate()).padStart(2, '0');
  const mo = String(now.getMonth() + 1).padStart(2, '0');
  const yyyy = now.getFullYear();
  const timeText = portrait
    ? `${hh}:${mm} ${dd}/${mo}`
    : `${hh}:${mm} ${WD[now.getDay()]} ${dd}/${mo}/${yyyy}`;

  const batColor =
    batteryPct <= 20 ? '#F85149' : batteryPct <= 40 ? '#E3B341' : '#3FB950';

  return (
    <>
      {/* Top 24px Status Bar */}
      <div
        onClick={() => setPanelOpen((v) => !v)}
        title="Nhấn để mở Cài đặt nhanh"
        className="absolute top-0 left-0 right-0 h-[24px] bg-[#161B22]/85 backdrop-blur-xs z-30 flex items-center justify-between px-1.5 text-[11px] text-white cursor-pointer select-none"
      >
        <div className="flex items-center gap-1.5">
          {settings.wifiEnabled && (
            <Wifi className="w-3 h-3 text-[#3FB950]" strokeWidth={2.3} />
          )}
          {settings.bluetoothEnabled && (
            <Bluetooth className="w-3 h-3 text-[#1F6FEB]" strokeWidth={2.3} />
          )}
          {settings.gpsEnabled && (
            <Navigation className="w-3 h-3 text-[#58A6FF]" strokeWidth={2.3} />
          )}
          {/* Battery */}
          <div className="flex items-center gap-1 ml-0.5">
            <div className="flex items-center">
              <div className="w-[20px] h-[10px] border border-white/90 rounded-[2px] p-[1px] flex items-center">
                <div
                  className="h-full rounded-[1px]"
                  style={{
                    width: `${Math.max(10, batteryPct)}%`,
                    backgroundColor: batColor,
                  }}
                />
              </div>
              <div className="w-[2px] h-[5px] bg-white/90 rounded-r-[1px]" />
            </div>
            <span className="text-[10px] tabular-nums">{batteryPct}%</span>
          </div>
        </div>

        <div className="text-[11px] font-medium tabular-nums">{timeText}</div>
      </div>

      {/* Quick Settings Backdrop + Shade */}
      {panelOpen && (
        <div
          onClick={() => setPanelOpen(false)}
          className="absolute inset-0 bg-black/50 z-40"
        >
          <div
            onClick={(e) => e.stopPropagation()}
            className="absolute top-[24px] left-0 right-0 bg-[#161B22] border-b border-[#30363D] px-2.5 pt-2.5 pb-2 shadow-xl"
          >
            {/* 5 round buttons */}
            <div className="flex items-center justify-between gap-1.5 mb-2.5">
              <button
                onClick={() => onUpdateSettings({ wifiEnabled: !settings.wifiEnabled })}
                className={`w-[38px] h-[38px] rounded-full flex items-center justify-center transition ${
                  settings.wifiEnabled ? 'bg-[#1F6FEB] text-white' : 'bg-[#30363D] text-[#8B949E]'
                }`}
                title="WiFi"
              >
                <Wifi className="w-4 h-4" />
              </button>
              <button
                onClick={() => onUpdateSettings({ bluetoothEnabled: !settings.bluetoothEnabled })}
                className={`w-[38px] h-[38px] rounded-full flex items-center justify-center transition ${
                  settings.bluetoothEnabled ? 'bg-[#1F6FEB] text-white' : 'bg-[#30363D] text-[#8B949E]'
                }`}
                title="Bluetooth"
              >
                <Bluetooth className="w-4 h-4" />
              </button>
              <button
                onClick={() => onUpdateSettings({ gpsEnabled: !settings.gpsEnabled })}
                className={`w-[38px] h-[38px] rounded-full flex items-center justify-center transition ${
                  settings.gpsEnabled ? 'bg-[#238636] text-white' : 'bg-[#30363D] text-[#8B949E]'
                }`}
                title="GPS"
              >
                <Navigation className="w-4 h-4" />
              </button>
              <button
                onClick={() =>
                  onUpdateSettings({
                    autoRotate: !settings.autoRotate,
                    orientation: settings.orientation === 'landscape' ? 'portrait' : 'landscape',
                  })
                }
                className={`w-[38px] h-[38px] rounded-full flex items-center justify-center transition ${
                  settings.autoRotate ? 'bg-[#D29922] text-white' : 'bg-[#30363D] text-[#8B949E]'
                }`}
                title="Xoay màn hình"
              >
                <RefreshCw className="w-4 h-4" />
              </button>
              <button
                onClick={() => {
                  setPanelOpen(false);
                  onSleepNow();
                }}
                className="w-[38px] h-[38px] rounded-full bg-[#8E1519] hover:bg-[#DA3633] text-white flex items-center justify-center transition"
                title="Ngủ màn hình"
              >
                <Power className="w-4 h-4" />
              </button>
            </div>

            {/* 3 sliders */}
            <div className="space-y-1.5 text-[11px] text-[#C9D1D9]">
              <div className="flex items-center gap-2">
                <Sun className="w-3.5 h-3.5 text-[#E3B341] shrink-0" />
                <input
                  type="range"
                  min={15}
                  max={100}
                  value={settings.brightness}
                  onChange={(e) => onUpdateSettings({ brightness: Number(e.target.value) })}
                  className="w-full accent-[#E3B341] h-1.5 cursor-pointer"
                />
              </div>
              <div className="flex items-center gap-2">
                <Volume2 className="w-3.5 h-3.5 text-[#58A6FF] shrink-0" />
                <input
                  type="range"
                  min={0}
                  max={100}
                  value={settings.volume}
                  onChange={(e) => onUpdateSettings({ volume: Number(e.target.value) })}
                  className="w-full accent-[#58A6FF] h-1.5 cursor-pointer"
                />
              </div>
              <div className="flex items-center gap-2">
                <span className="text-[9px] font-bold w-3.5 text-center text-[#3FB950] shrink-0">MIC</span>
                <input
                  type="range"
                  min={0}
                  max={100}
                  value={settings.micGain}
                  onChange={(e) => onUpdateSettings({ micGain: Number(e.target.value) })}
                  className="w-full accent-[#3FB950] h-1.5 cursor-pointer"
                />
              </div>
            </div>

            <div
              onClick={() => setPanelOpen(false)}
              className="w-9 h-1 bg-[#484F58] rounded-full mx-auto mt-2 cursor-pointer"
            />
          </div>
        </div>
      )}
    </>
  );
};
