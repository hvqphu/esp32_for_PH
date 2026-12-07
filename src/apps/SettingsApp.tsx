import React, { useState } from 'react';
import { ChevronLeft, Sun, RotateCw, Moon, Cpu, Trash2 } from 'lucide-react';
import { SystemSettings } from '../types';

interface SettingsAppProps {
  settings: SystemSettings;
  onUpdateSettings: (patch: Partial<SystemSettings>) => void;
  onFactoryReset: () => void;
  onBack: () => void;
}

type SubPage = 'root' | 'diag';

export const SettingsApp: React.FC<SettingsAppProps> = ({
  settings,
  onUpdateSettings,
  onFactoryReset,
  onBack,
}) => {
  const [page, setPage] = useState<SubPage>('root');

  return (
    <div className="w-full h-full bg-[#0D1117] text-[#E6EDF3] pt-[26px] px-2 pb-2 flex flex-col select-none overflow-hidden">
      <div className="flex items-center justify-between mb-1.5">
        <button
          onClick={() => (page === 'root' ? onBack() : setPage('root'))}
          className="h-[24px] px-2 rounded-full bg-[#161B22] border border-[#30363D] text-[11px] flex items-center gap-0.5 cursor-pointer"
        >
          <ChevronLeft className="w-3.5 h-3.5" /> Back
        </button>
        <span className="text-[12px] font-semibold">
          {page === 'root' ? 'Cài đặt' : 'Chẩn đoán & Phần cứng'}
        </span>
        <div className="w-10" />
      </div>

      {page === 'root' ? (
        <div className="flex-1 overflow-y-auto no-scrollbar space-y-1.5">
          {/* Brightness */}
          <div className="bg-[#21262D] rounded-lg px-2.5 py-2 flex items-center justify-between gap-2">
            <span className="text-[11px] flex items-center gap-1.5 shrink-0">
              <Sun className="w-3.5 h-3.5 text-[#E3B341]" /> Độ sáng
            </span>
            <input
              type="range"
              min={15}
              max={100}
              value={settings.brightness}
              onChange={(e) => onUpdateSettings({ brightness: Number(e.target.value) })}
              className="w-28 accent-[#E3B341] cursor-pointer"
            />
          </div>

          {/* Orientation */}
          <div className="bg-[#21262D] rounded-lg px-2.5 py-2 flex items-center justify-between">
            <span className="text-[11px] flex items-center gap-1.5">
              <RotateCw className="w-3.5 h-3.5 text-[#58A6FF]" /> Xoay màn hình
            </span>
            <button
              onClick={() =>
                onUpdateSettings({
                  orientation: settings.orientation === 'landscape' ? 'portrait' : 'landscape',
                })
              }
              className="px-2 py-0.5 rounded bg-[#1F6FEB] text-white text-[10px] font-medium cursor-pointer"
            >
              {settings.orientation === 'landscape' ? 'Ngang 480×320' : 'Dọc 320×480'}
            </button>
          </div>

          {/* Sleep timeout */}
          <div className="bg-[#21262D] rounded-lg px-2.5 py-2 flex items-center justify-between">
            <span className="text-[11px] flex items-center gap-1.5">
              <Moon className="w-3.5 h-3.5 text-[#A371F7]" /> Màn hình ngủ
            </span>
            <select
              value={settings.sleepSec}
              onChange={(e) => onUpdateSettings({ sleepSec: Number(e.target.value) })}
              className="bg-[#30363D] text-white text-[10px] rounded px-1.5 py-0.5 outline-none cursor-pointer"
            >
              <option value={0}>Không tắt</option>
              <option value={30}>30 giây</option>
              <option value={60}>60 giây</option>
              <option value={180}>3 phút</option>
            </select>
          </div>

          {/* Diagnostics */}
          <button
            onClick={() => setPage('diag')}
            className="w-full bg-[#21262D] hover:bg-[#30363D] rounded-lg px-2.5 py-2 flex items-center justify-between text-[11px] cursor-pointer"
          >
            <span className="flex items-center gap-1.5">
              <Cpu className="w-3.5 h-3.5 text-[#3FB950]" /> Chẩn đoán &amp; Log
            </span>
            <span className="text-[#8B949E]">›</span>
          </button>

          {/* Factory reset */}
          <button
            onClick={onFactoryReset}
            className="w-full bg-[#8E1519]/60 hover:bg-[#DA3633] rounded-lg px-2.5 py-2 flex items-center justify-center gap-1.5 text-[11px] text-white cursor-pointer"
          >
            <Trash2 className="w-3.5 h-3.5" /> Khôi phục gốc
          </button>
        </div>
      ) : (
        <div className="flex-1 overflow-y-auto no-scrollbar bg-[#161B22] rounded-lg p-2.5 text-[10px] space-y-1 font-mono">
          <div className="text-[#3FB950]">[OK] 3.5&quot; LCD 320×480 Capacitive Touch</div>
          <div className="text-[#3FB950]">[OK] I2C Header: SDA=IO38, SCL=IO39</div>
          <div className="text-[#3FB950]">[OK] GPIO Header: IO45, IO46 · RGB LED</div>
          <div className="text-[#3FB950]">[OK] Speaker 8002B · BAT · UART · TF</div>
          <div className="text-[#3FB950]">[OK] Open-Meteo API + JK02 BLE Parser</div>
          <div className="text-[#E3B341]">[SIM] MPU9250 / BMP280 / Battery</div>
          <div className="text-[#8B949E]">[HW-ONLY] IR RMT / WiFi CSI / SD_MMC</div>
        </div>
      )}
    </div>
  );
};
