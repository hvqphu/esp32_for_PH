import React, { useEffect, useState } from 'react';

interface BootScreenProps {
  title: string;
  tag: string;
  logoDataUrl: string | null;
  onFinish: () => void;
}

const CHECKS = [
  { tag: 'flash', msg: 'WebStorage ok' },
  { tag: 'psram', msg: '8192 KB (OPI PSRAM)' },
  { tag: 'ram', msg: 'ok' },
  { tag: 'display', msg: '3.5" ok 480x320' },
  { tag: 'touch', msg: 'Capacitive Touch ok' },
  { tag: 'codec', msg: '8002B Speaker / WebAudio' },
  { tag: 'pin', msg: 'BAT Connector / USB-C' },
  { tag: 'i2c', msg: 'SDA IO38 / SCL IO39' },
  { tag: 'gpio', msg: 'Header IO45 / IO46' },
  { tag: 'bmp280', msg: 'Open-Meteo Sync' },
  { tag: 'sd', msg: 'TF MicroSD Slot' },
  { tag: 'wifi', msg: 'Online (HTTPS)' },
];

export const BootScreen: React.FC<BootScreenProps> = ({ title, tag, logoDataUrl, onFinish }) => {
  const [step, setStep] = useState(0);

  useEffect(() => {
    const timer = window.setInterval(() => {
      setStep((prev) => {
        if (prev >= CHECKS.length) {
          window.clearInterval(timer);
          return prev;
        }
        return prev + 1;
      });
    }, 130);
    const doneTimer = window.setTimeout(onFinish, 2000);
    return () => {
      window.clearInterval(timer);
      window.clearTimeout(doneTimer);
    };
  }, [onFinish]);

  const current = CHECKS[Math.min(step, CHECKS.length - 1)];
  const pct = Math.min(100, Math.round((step / CHECKS.length) * 100));

  return (
    <div
      onClick={onFinish}
      className="w-full h-full bg-[#0D1117] flex flex-col items-center justify-center px-6 select-none cursor-pointer"
    >
      {/* Logo */}
      <div className="w-[112px] h-[96px] flex items-center justify-center mb-1.5">
        {logoDataUrl ? (
          <img src={logoDataUrl} alt="Boot logo" className="max-w-[108px] max-h-[92px] object-contain rounded" />
        ) : (
          <svg width="96" height="86" viewBox="0 0 92 84" fill="none">
            <rect x="4" y="2" width="84" height="60" rx="8" fill="#293866" />
            <rect x="11" y="9" width="70" height="46" rx="4" fill="#2196F3" />
            <rect x="18" y="16" width="56" height="32" rx="3" fill="#0F5A82" />
            <rect x="40" y="62" width="12" height="10" fill="#293866" />
            <rect x="22" y="72" width="48" height="7" rx="3" fill="#293866" />
          </svg>
        )}
      </div>

      {/* Title & Tag */}
      <div className="text-[22px] font-bold tracking-wide text-white text-center leading-tight truncate max-w-full">
        {title || 'SMART DISPLAY'}
      </div>
      <div className="text-[12px] text-[#8B949E] mt-0.5 text-center truncate max-w-full">
        {tag || 'ESP32-S3  3.5" 320x480'}
      </div>

      {/* Progress Bar */}
      <div className="w-[240px] h-[7px] bg-[#21262D] rounded-full overflow-hidden mt-4">
        <div
          className="h-full bg-[#238636] transition-all duration-150"
          style={{ width: `${pct}%` }}
        />
      </div>

      <div className="text-[11px] text-[#8B949E] mt-2 h-4">
        {step >= CHECKS.length ? 'Sẵn sàng' : `${current.tag}: ${current.msg}`}
      </div>
      <div className="text-[11px] text-[#3FB950] font-medium">
        OK {Math.min(step, CHECKS.length)} &nbsp; LỖI 0
      </div>
    </div>
  );
};
