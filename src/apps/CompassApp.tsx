import React, { useEffect, useState } from 'react';
import { ChevronLeft } from 'lucide-react';

interface CompassAppProps {
  portrait: boolean;
  onBack: () => void;
}

const MAX_PTS = 36;

export const CompassApp: React.FC<CompassAppProps> = ({ portrait, onBack }) => {
  const [heading, setHeading] = useState(25);
  const [pitch, setPitch] = useState(4);
  const [roll, setRoll] = useState(-3);
  const [liveSensor, setLiveSensor] = useState(false);
  const [accSeries, setAccSeries] = useState<Array<[number, number, number]>>(() =>
    Array.from({ length: MAX_PTS }, () => [0.02, -0.04, 0.99])
  );

  useEffect(() => {
    const onOrient = (e: DeviceOrientationEvent) => {
      if (e.alpha !== null) {
        setLiveSensor(true);
        setHeading(Math.round(e.alpha));
        setPitch(Math.round(e.beta || 0));
        setRoll(Math.round(e.gamma || 0));
      }
    };
    window.addEventListener('deviceorientation', onOrient);
    return () => window.removeEventListener('deviceorientation', onOrient);
  }, []);

  useEffect(() => {
    const id = window.setInterval(() => {
      const pRad = (pitch * Math.PI) / 180;
      const rRad = (roll * Math.PI) / 180;
      const ax = Math.sin(rRad) + (Math.random() - 0.5) * 0.04;
      const ay = Math.sin(pRad) + (Math.random() - 0.5) * 0.04;
      const az = Math.cos(pRad) * Math.cos(rRad) + (Math.random() - 0.5) * 0.03;
      setAccSeries((prev) => [...prev.slice(1), [ax, ay, az]]);
    }, 150);
    return () => window.clearInterval(id);
  }, [pitch, roll]);

  const dirs = ['Bắc', 'ĐB', 'Đông', 'ĐN', 'Nam', 'TN', 'Tây', 'TB'];
  const dirLabel = dirs[Math.round((((heading % 360) + 360) % 360) / 45) % 8];

  const makePath = (axisIdx: 0 | 1 | 2) => {
    return accSeries
      .map((pt, i) => {
        const x = (i / (MAX_PTS - 1)) * 180;
        const y = 18 - Math.max(-1.4, Math.min(1.4, pt[axisIdx])) * 11;
        return `${i === 0 ? 'M' : 'L'}${x.toFixed(1)},${y.toFixed(1)}`;
      })
      .join(' ');
  };

  const latest = accSeries[accSeries.length - 1];

  return (
    <div className="w-full h-full bg-[#0B0F14] text-[#F0F6FC] pt-[26px] px-2 pb-2 flex flex-col justify-between select-none">
      {/* Header */}
      <div className="flex items-center justify-between">
        <button
          onClick={onBack}
          className="h-[24px] px-2 rounded-full bg-[#161B22] border border-[#30363D] text-[11px] flex items-center gap-0.5 cursor-pointer"
        >
          <ChevronLeft className="w-3.5 h-3.5" /> Back
        </button>
        <span className="text-[13px] font-semibold">MPU · La bàn</span>
        <span className="text-[10px] text-[#3FB950]">
          {liveSensor ? 'Sensor thật' : 'BMP280 1011 hPa'}
        </span>
      </div>

      {/* Main Content */}
      <div className={`flex-1 flex ${portrait ? 'flex-col' : 'flex-row'} items-center gap-2 my-1`}>
        {/* 3-Axis Live Chart */}
        <div className="flex-1 w-full bg-[#121820] border border-[#222B36] rounded-lg p-2 flex flex-col justify-between">
          <div className="flex items-center justify-between text-[10px]">
            <span className="text-[#FF5A64] font-medium">Gia tốc g (X / Y / Z)</span>
            <span className="text-[#8B949E] tabular-nums">
              {latest[0].toFixed(2)} {latest[1].toFixed(2)} {latest[2].toFixed(2)}
            </span>
          </div>
          <svg viewBox="0 0 180 36" className="w-full h-[54px] my-1">
            <line x1="0" y1="18" x2="180" y2="18" stroke="#222B36" strokeWidth="1" />
            <path d={makePath(0)} fill="none" stroke="#FF3B1F" strokeWidth="1.6" />
            <path d={makePath(1)} fill="none" stroke="#D4FF7A" strokeWidth="1.6" />
            <path d={makePath(2)} fill="none" stroke="#6CB8FF" strokeWidth="1.6" />
          </svg>
          <div className="grid grid-cols-2 gap-1.5 text-[10px] text-[#8B949E]">
            <div>
              Pitch: <span className="text-white font-semibold">{pitch}°</span>
              <input
                type="range"
                min={-45}
                max={45}
                value={pitch}
                onChange={(e) => setPitch(Number(e.target.value))}
                className="w-full h-1 accent-[#6CB8FF] cursor-pointer"
              />
            </div>
            <div>
              Roll: <span className="text-white font-semibold">{roll}°</span>
              <input
                type="range"
                min={-45}
                max={45}
                value={roll}
                onChange={(e) => setRoll(Number(e.target.value))}
                className="w-full h-1 accent-[#D4FF7A] cursor-pointer"
              />
            </div>
          </div>
        </div>

        {/* Compass Ring */}
        <div className="flex flex-col items-center justify-center shrink-0 px-1">
          <div className="relative w-[78px] h-[78px] rounded-full border-[3px] border-[#FF3B1F] flex items-center justify-center">
            <span className="absolute top-0.5 text-[10px] font-bold text-[#FF5A64]">N</span>
            <span className="absolute bottom-0.5 text-[10px] font-bold text-[#8B949E]">S</span>
            <div
              className="w-[3px] h-[54px] rounded-full transition-transform duration-150 flex flex-col justify-between items-center"
              style={{ transform: `rotate(${heading}deg)` }}
            >
              <div className="w-2.5 h-2.5 bg-[#FF3B1F] rotate-45 -mt-0.5" />
              <div className="w-[3px] flex-1 bg-gradient-to-b from-[#FF3B1F] to-[#484F58]" />
            </div>
          </div>
          <div className="text-[12px] font-bold mt-1 tabular-nums">
            {heading}° {dirLabel}
          </div>
          <input
            type="range"
            min={0}
            max={359}
            value={heading}
            onChange={(e) => setHeading(Number(e.target.value))}
            className="w-[82px] h-1 accent-[#FF3B1F] mt-1 cursor-pointer"
          />
        </div>
      </div>
    </div>
  );
};
