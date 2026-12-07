import React, { useCallback, useEffect, useRef, useState } from 'react';
import { RotateCw, Power, Home, Globe, Moon, X } from 'lucide-react';
import { AlarmItem, AppId, DeviceState, RingEvent, SystemSettings } from './types';
import { BootScreen } from './components/BootScreen';
import { StatusBar } from './components/StatusBar';
import { HomeScreen } from './components/HomeScreen';
import { WebPortal } from './components/WebPortal';
import { CalculatorApp } from './apps/CalculatorApp';
import { TimerApp } from './apps/TimerApp';
import { WeatherApp } from './apps/WeatherApp';
import { BmsApp } from './apps/BmsApp';
import { CompassApp } from './apps/CompassApp';
import { GamesApp } from './apps/GamesApp';
import { RadioApp } from './apps/RadioApp';
import { VisualizerApp } from './apps/VisualizerApp';
import { SettingsApp } from './apps/SettingsApp';
import { HardwareStubApp } from './apps/HardwareStubApp';
import { playSfx } from './lib/sound';

const DEFAULT_SETTINGS: SystemSettings = {
  wifiEnabled: true,
  bluetoothEnabled: true,
  gpsEnabled: true,
  autoRotate: true,
  orientation: 'landscape',
  brightness: 100,
  volume: 75,
  micGain: 60,
  sleepSec: 0,
  city: 'hcm',
  soundFx: true,
};

const DEFAULT_DEVICE: DeviceState = {
  bootTitle: 'SMART DISPLAY',
  bootTag: 'ESP32-S3  3.5" 320x480',
  bootLogoDataUrl: null,
  wallpaperDataUrl: null,
  radios: [],
  files: [],
};

export function App() {
  const [settings, setSettings] = useState<SystemSettings>(() => {
    try {
      const raw = localStorage.getItem('esp32_settings');
      return raw ? { ...DEFAULT_SETTINGS, ...JSON.parse(raw) } : DEFAULT_SETTINGS;
    } catch {
      return DEFAULT_SETTINGS;
    }
  });

  const [alarms, setAlarms] = useState<AlarmItem[]>(() => {
    try {
      const raw = localStorage.getItem('esp32_alarms');
      return raw ? JSON.parse(raw) : [];
    } catch {
      return [];
    }
  });

  const [deviceState, setDeviceState] = useState<DeviceState>(DEFAULT_DEVICE);
  const [booting, setBooting] = useState(true);
  const [sleeping, setSleeping] = useState(false);
  const [currentApp, setCurrentApp] = useState<AppId>('home');
  const [scale, setScale] = useState<number>(1.25);
  const [showPortal, setShowPortal] = useState(true);
  const [portalTab, setPortalTab] = useState<'upload' | 'boot' | 'radio' | 'log' | 'hw'>('hw');
  const [ring, setRing] = useState<RingEvent | null>(null);

  const lastFiredMinRef = useRef<number>(-1);

  const fetchDeviceState = useCallback(async () => {
    try {
      const res = await fetch('/api/device/state');
      if (res.ok) {
        const json = (await res.json()) as DeviceState;
        setDeviceState(json);
      }
    } catch {
      // ignore transient network errors
    }
  }, []);

  useEffect(() => {
    fetchDeviceState();
  }, [fetchDeviceState]);

  const updateSettings = useCallback((patch: Partial<SystemSettings>) => {
    setSettings((prev) => {
      const next = { ...prev, ...patch };
      localStorage.setItem('esp32_settings', JSON.stringify(next));
      return next;
    });
  }, []);

  const updateAlarms = useCallback((next: AlarmItem[]) => {
    setAlarms(next);
    localStorage.setItem('esp32_alarms', JSON.stringify(next));
  }, []);

  const triggerRing = useCallback(
    (title: string, subtitle: string) => {
      setSleeping(false);
      setRing({ title, subtitle });
      playSfx('alarm', settings.volume, true);
    },
    [settings.volume]
  );

  // Global alarm loop (mirrors timer_alarm_loop)
  useEffect(() => {
    const id = window.setInterval(() => {
      const now = new Date();
      const key = now.getFullYear() * 525600 + now.getMonth() * 44640 + now.getDate() * 1440 + now.getHours() * 60 + now.getMinutes();
      if (now.getSeconds() > 5 || key === lastFiredMinRef.current) return;

      const idx = alarms.findIndex(
        (a) => a.enabled && a.hour === now.getHours() && a.minute === now.getMinutes()
      );
      if (idx >= 0) {
        const a = alarms[idx];
        lastFiredMinRef.current = key;
        if (!a.daily) {
          const next = [...alarms];
          next[idx] = { ...a, enabled: false };
          updateAlarms(next);
        }
        const hh = String(a.hour).padStart(2, '0');
        const mm = String(a.minute).padStart(2, '0');
        triggerRing(`${hh}:${mm}`, `Báo thức ${hh}:${mm}`);
      }
    }, 500);
    return () => window.clearInterval(id);
  }, [alarms, triggerRing, updateAlarms]);

  // Repeat alarm beep while ringing
  useEffect(() => {
    if (!ring) return;
    const id = window.setInterval(() => {
      playSfx('alarm', settings.volume, true);
    }, 1400);
    return () => window.clearInterval(id);
  }, [ring, settings.volume]);

  const handleFactoryReset = () => {
    localStorage.removeItem('esp32_settings');
    localStorage.removeItem('esp32_alarms');
    localStorage.removeItem('esp32_games_best');
    setSettings(DEFAULT_SETTINGS);
    setAlarms([]);
    setCurrentApp('home');
    setBooting(true);
  };

  const portrait = settings.orientation === 'portrait';
  const baseW = portrait ? 320 : 480;
  const baseH = portrait ? 480 : 320;

  return (
    <div className="min-h-screen bg-[#080B10] text-[#E6EDF3] flex flex-col">
      {/* Top Toolbar */}
      <header className="border-b border-[#21262D] bg-[#0D1117]/90 backdrop-blur px-4 py-2.5 flex flex-wrap items-center justify-between gap-3">
        <div className="flex items-center gap-2.5">
          <div className="w-2.5 h-2.5 rounded-full bg-[#3FB950]" />
          <div>
            <h1 className="text-sm font-bold text-white leading-tight">
              ESP32-S3 Smart Display 3.5&quot; (Web Edition)
            </h1>
            <p className="text-[11px] text-[#8B949E]">
              3.5&quot; Capacitive Touch · {baseW}×{baseH}
            </p>
          </div>
        </div>

        <div className="flex flex-wrap items-center gap-2 text-xs">
          <button
            onClick={() =>
              updateSettings({ orientation: portrait ? 'landscape' : 'portrait' })
            }
            className="px-2.5 py-1.5 rounded-lg bg-[#21262D] hover:bg-[#30363D] flex items-center gap-1.5 cursor-pointer"
          >
            <RotateCw className="w-3.5 h-3.5 text-[#58A6FF]" />
            {portrait ? 'Dọc 320×480' : 'Ngang 480×320'}
          </button>

          <select
            value={scale}
            onChange={(e) => setScale(Number(e.target.value))}
            className="px-2 py-1.5 rounded-lg bg-[#21262D] text-white outline-none cursor-pointer"
            title="Phóng to màn hình"
          >
            <option value={1}>1× ({baseW}px)</option>
            <option value={1.25}>1.25×</option>
            <option value={1.5}>1.5×</option>
            <option value={1.75}>1.75×</option>
          </select>

          <button
            onClick={() => {
              setSleeping(false);
              setCurrentApp('home');
            }}
            className="px-2.5 py-1.5 rounded-lg bg-[#21262D] hover:bg-[#30363D] flex items-center gap-1 cursor-pointer"
          >
            <Home className="w-3.5 h-3.5" /> Home
          </button>

          <button
            onClick={() => {
              setSleeping(false);
              setBooting(true);
              setCurrentApp('home');
            }}
            className="px-2.5 py-1.5 rounded-lg bg-[#21262D] hover:bg-[#30363D] flex items-center gap-1 cursor-pointer"
          >
            <Power className="w-3.5 h-3.5 text-[#3FB950]" /> Boot lại
          </button>

          <button
            onClick={() => setShowPortal((v) => !v)}
            className={`px-2.5 py-1.5 rounded-lg flex items-center gap-1.5 font-medium cursor-pointer ${
              showPortal
                ? 'bg-[#1F6FEB] text-white'
                : 'bg-[#21262D] hover:bg-[#30363D] text-[#E6EDF3]'
            }`}
          >
            <Globe className="w-3.5 h-3.5" /> Web Portal
          </button>
        </div>
      </header>

      {/* Workspace */}
      <main className="flex-1 p-4 md:p-6 flex flex-col lg:flex-row items-center lg:items-start justify-center gap-6">
        {/* Physical ESP32-S3 Bezel Wrapper */}
        <div className="flex flex-col items-center justify-center shrink-0">
          <div className="p-4 rounded-[26px] bg-gradient-to-b from-[#1E242C] to-[#12161C] border border-[#30363D] shadow-[0_24px_60px_rgba(0,0,0,0.65)]">
            {/* Scaled Display Viewport */}
            <div
              className="relative overflow-hidden rounded-[6px] border border-black bg-[#0D1117]"
              style={{
                width: baseW * scale,
                height: baseH * scale,
              }}
            >
              <div
                className="relative origin-top-left overflow-hidden"
                style={{
                  width: baseW,
                  height: baseH,
                  transform: `scale(${scale})`,
                  filter: `brightness(${Math.max(0.25, settings.brightness / 100)})`,
                }}
              >
                {booting ? (
                  <BootScreen
                    title={deviceState.bootTitle}
                    tag={deviceState.bootTag}
                    logoDataUrl={deviceState.bootLogoDataUrl}
                    onFinish={() => setBooting(false)}
                  />
                ) : (
                  <>
                    {/* App Content */}
                    {currentApp === 'home' && (
                      <HomeScreen
                        wallpaperDataUrl={deviceState.wallpaperDataUrl}
                        portrait={portrait}
                        onOpenApp={(id) => setCurrentApp(id)}
                        onSleep={() => setSleeping(true)}
                      />
                    )}
                    {currentApp === 'calculator' && (
                      <CalculatorApp portrait={portrait} onBack={() => setCurrentApp('home')} />
                    )}
                    {currentApp === 'timer' && (
                      <TimerApp
                        portrait={portrait}
                        onBack={() => setCurrentApp('home')}
                        alarms={alarms}
                        onChangeAlarms={updateAlarms}
                        onTriggerRing={triggerRing}
                      />
                    )}
                    {currentApp === 'weather' && (
                      <WeatherApp
                        portrait={portrait}
                        onBack={() => setCurrentApp('home')}
                        defaultCity={settings.city}
                        onSelectCity={(city) => updateSettings({ city })}
                      />
                    )}
                    {currentApp === 'bms' && (
                      <BmsApp portrait={portrait} onBack={() => setCurrentApp('home')} />
                    )}
                    {currentApp === 'compass' && (
                      <CompassApp portrait={portrait} onBack={() => setCurrentApp('home')} />
                    )}
                    {currentApp === 'games' && (
                      <GamesApp
                        portrait={portrait}
                        volume={settings.volume}
                        onBack={() => setCurrentApp('home')}
                      />
                    )}
                    {currentApp === 'radio' && (
                      <RadioApp
                        radios={deviceState.radios}
                        volume={settings.volume}
                        onBack={() => setCurrentApp('home')}
                      />
                    )}
                    {currentApp === 'visualizer' && (
                      <VisualizerApp onBack={() => setCurrentApp('home')} />
                    )}
                    {currentApp === 'settings' && (
                      <SettingsApp
                        settings={settings}
                        onUpdateSettings={updateSettings}
                        onFactoryReset={handleFactoryReset}
                        onBack={() => setCurrentApp('home')}
                      />
                    )}
                    {(currentApp === 'upload' ||
                      currentApp === 'gps' ||
                      currentApp === 'map' ||
                      currentApp === 'aichat' ||
                      currentApp === 'media' ||
                      currentApp === 'ir' ||
                      currentApp === 'camscan' ||
                      currentApp === 'wall') && (
                      <HardwareStubApp
                        appId={currentApp}
                        onBack={() => setCurrentApp('home')}
                        onOpenPortalTab={(tab) => {
                          setShowPortal(true);
                          setPortalTab(tab);
                        }}
                      />
                    )}

                    {/* Global Top Status Bar + Quick Settings */}
                    <StatusBar
                      settings={settings}
                      onUpdateSettings={updateSettings}
                      onSleepNow={() => setSleeping(true)}
                      portrait={portrait}
                    />

                    {/* Alarm / Countdown Ring Overlay */}
                    {ring && (
                      <div className="absolute inset-0 bg-[#0B0F14] z-50 flex flex-col items-center justify-between py-6 px-4 text-center">
                        <div className="text-[36px] font-bold text-[#F0F6FC] mt-2">
                          {ring.title}
                        </div>
                        <div className="text-[14px] text-[#8B949E]">{ring.subtitle}</div>
                        <button
                          onClick={() => setRing(null)}
                          className="w-[180px] h-[44px] rounded-full bg-[#F85149] text-white text-[14px] font-semibold flex items-center justify-center gap-1.5 cursor-pointer shadow-lg"
                        >
                          <X className="w-4 h-4" /> Tắt
                        </button>
                      </div>
                    )}

                    {/* Sleep Mode Overlay */}
                    {sleeping && (
                      <div
                        onClick={() => setSleeping(false)}
                        className="absolute inset-0 bg-black z-50 flex flex-col items-center justify-center cursor-pointer select-none"
                      >
                        <Moon className="w-6 h-6 text-[#30363D] mb-2" />
                        <span className="text-[11px] text-[#484F58]">Chạm để đánh thức</span>
                      </div>
                    )}
                  </>
                )}
              </div>
            </div>

            {/* Bezel Label */}
            <div className="mt-2.5 flex items-center justify-between px-1 text-[10px] text-[#6E7681]">
              <span>3.5&quot; LCD 320×480 · Capacitive Touch · 8002B</span>
              <span>USB-C · BOOT / RESET</span>
            </div>
          </div>
        </div>

        {/* Companion Device Web Portal */}
        {showPortal && (
          <div className="w-full max-w-[460px] h-[540px]">
            <WebPortal
              deviceState={deviceState}
              activeTab={portalTab}
              onTabChange={setPortalTab}
              onRefreshState={fetchDeviceState}
              onReplayBoot={() => {
                setSleeping(false);
                setBooting(true);
              }}
            />
          </div>
        )}
      </main>
    </div>
  );
}

export default App;
