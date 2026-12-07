import React, { useCallback, useEffect, useState } from 'react';
import { ChevronLeft, MapPin, RefreshCw, Sun, Cloud, CloudRain, CloudLightning, CloudFog, Snowflake } from 'lucide-react';
import { solarToLunar } from '../lib/lunar';

interface WeatherAppProps {
  portrait: boolean;
  onBack: () => void;
  defaultCity: string;
  onSelectCity: (city: string) => void;
}

interface ForecastDay {
  date: string;
  wcode: number;
  tempMax: number;
}

interface WeatherData {
  place: string;
  temp: number;
  hum: number;
  wind: number;
  wcode: number;
  isDay: boolean;
  forecast: ForecastDay[];
}

const WDAY_FULL = ['Chủ Nhật', 'Thứ Hai', 'Thứ Ba', 'Thứ Tư', 'Thứ Năm', 'Thứ Sáu', 'Thứ Bảy'];
const WDAY_SHORT = ['CN', 'T2', 'T3', 'T4', 'T5', 'T6', 'T7'];

function wcodeDesc(w: number): string {
  if (w === 0) return 'Trời quang';
  if (w === 1) return 'Ít mây';
  if (w === 2) return 'Trời có mây';
  if (w === 3) return 'Nhiều mây';
  if (w === 45 || w === 48) return 'Sương mù';
  if (w >= 51 && w <= 57) return 'Mưa phùn';
  if (w >= 61 && w <= 67) return 'Mưa';
  if (w >= 71 && w <= 77) return 'Tuyết';
  if (w >= 80 && w <= 82) return 'Mưa rào';
  if (w >= 95) return 'Giông bão';
  return 'Không rõ';
}

function bgFor(code: number, day: boolean): string {
  if (code >= 95) return '#1A1A24';
  if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) return day ? '#3C4F63' : '#26323F';
  if ((code >= 71 && code <= 77) || code === 85 || code === 86) return '#6F8399';
  if (code === 45 || code === 48) return '#7D8791';
  if (code === 3) return day ? '#6B7C8C' : '#2E3744';
  if (code === 2) return day ? '#4A7FB5' : '#1B2A4A';
  return day ? '#2F80ED' : '#0F1E45';
}

const WeatherIcon: React.FC<{ code: number; className?: string }> = ({ code, className = 'w-5 h-5' }) => {
  if (code >= 95) return <CloudLightning className={`${className} text-[#FFE14A]`} />;
  if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) {
    return <CloudRain className={`${className} text-[#9CC8F5]`} />;
  }
  if ((code >= 71 && code <= 77) || code === 85 || code === 86) {
    return <Snowflake className={`${className} text-white`} />;
  }
  if (code === 45 || code === 48) return <CloudFog className={`${className} text-[#D0D7DE]`} />;
  if (code === 0 || code === 1) return <Sun className={`${className} text-[#FFC83D]`} />;
  return <Cloud className={`${className} text-[#E6EDF3]`} />;
};

export const WeatherApp: React.FC<WeatherAppProps> = ({
  portrait,
  onBack,
  defaultCity,
  onSelectCity,
}) => {
  const [data, setData] = useState<WeatherData | null>(null);
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);
  const [now, setNow] = useState(() => new Date());

  const loadWeather = useCallback(async (city: string, coords?: { lat: number; lon: number }) => {
    setLoading(true);
    setError(null);
    try {
      const qs = coords
        ? `lat=${coords.lat}&lon=${coords.lon}`
        : `city=${encodeURIComponent(city)}`;
      const res = await fetch(`/api/weather?${qs}`);
      if (!res.ok) throw new Error('Không lấy được dữ liệu');
      const json = (await res.json()) as WeatherData;
      setData(json);
    } catch {
      setError('Không có kết nối internet');
    } finally {
      setLoading(false);
    }
  }, []);

  useEffect(() => {
    loadWeather(defaultCity);
  }, [defaultCity, loadWeather]);

  useEffect(() => {
    const t = window.setInterval(() => setNow(new Date()), 10000);
    return () => window.clearInterval(t);
  }, []);

  const handleUseGps = () => {
    if (!navigator.geolocation) return;
    navigator.geolocation.getCurrentPosition(
      (pos) => {
        loadWeather(defaultCity, { lat: pos.coords.latitude, lon: pos.coords.longitude });
      },
      () => {}
    );
  };

  const bg = data ? bgFor(data.wcode, data.isDay) : '#1B3A5C';
  const lunar = solarToLunar(now.getDate(), now.getMonth() + 1, now.getFullYear());

  return (
    <div
      className="relative w-full h-full text-white pt-[28px] px-2 pb-2 flex flex-col justify-between overflow-hidden select-none transition-colors duration-500"
      style={{ backgroundColor: bg }}
    >
      {/* Ambient Sun / Moon glow matching weather.cpp scene */}
      <div className="absolute -top-2 -right-3 w-20 h-20 rounded-full bg-white/10 pointer-events-none" />
      <div className="absolute top-3 right-2 w-10 h-10 rounded-full bg-[#FFD54A]/35 pointer-events-none" />

      {/* Top row */}
      <div className="relative z-10 flex items-center justify-between gap-1">
        <button
          onClick={onBack}
          className="h-[24px] px-2 rounded-full bg-black/25 text-[11px] flex items-center gap-0.5 cursor-pointer"
        >
          <ChevronLeft className="w-3.5 h-3.5" /> Back
        </button>

        <div className="flex items-center gap-1">
          <select
            value={defaultCity}
            onChange={(e) => onSelectCity(e.target.value)}
            className="bg-black/25 text-white text-[11px] rounded px-1.5 py-0.5 outline-none cursor-pointer"
          >
            <option value="hcm" className="text-black">TP.HCM</option>
            <option value="hanoi" className="text-black">Hà Nội</option>
            <option value="danang" className="text-black">Đà Nẵng</option>
            <option value="cantho" className="text-black">Cần Thơ</option>
            <option value="dalat" className="text-black">Đà Lạt</option>
          </select>
          <button
            onClick={handleUseGps}
            title="Vị trí GPS"
            className="p-1 rounded bg-black/25 hover:bg-black/40 cursor-pointer"
          >
            <MapPin className="w-3 h-3" />
          </button>
          <button
            onClick={() => loadWeather(defaultCity)}
            title="Làm mới"
            className="p-1 rounded bg-black/25 hover:bg-black/40 cursor-pointer"
          >
            <RefreshCw className={`w-3 h-3 ${loading ? 'animate-spin' : ''}`} />
          </button>
        </div>
      </div>

      {/* Main Temperature & Clock */}
      <div className={`relative z-10 flex ${portrait ? 'flex-col gap-1.5 my-1' : 'items-center justify-between my-1'}`}>
        <div>
          <div className="text-[30px] font-bold leading-none tabular-nums">
            {String(now.getHours()).padStart(2, '0')}:{String(now.getMinutes()).padStart(2, '0')}
          </div>
          <div className="text-[11px] text-white/85 mt-0.5">
            {WDAY_FULL[now.getDay()]} · {String(now.getDate()).padStart(2, '0')}/
            {String(now.getMonth() + 1).padStart(2, '0')}
          </div>
          <div className="text-[10px] text-[#FFE08A]">
            AL: {String(lunar.day).padStart(2, '0')}/{String(lunar.month).padStart(2, '0')}/{lunar.year}
          </div>
        </div>

        <div className={`${portrait ? 'flex items-center justify-between bg-black/20 rounded-xl px-3 py-2' : 'text-right'}`}>
          <div className="flex items-center justify-end gap-1.5">
            {data && <WeatherIcon code={data.wcode} className="w-8 h-8" />}
            <span className="text-[28px] font-bold tabular-nums">
              {data ? `${Math.round(data.temp)}°C` : '--°C'}
            </span>
          </div>
          <div className="text-[10px] text-white/90 leading-tight mt-0.5">
            {error ? (
              error
            ) : data ? (
              <>
                <div className="font-medium">{data.place} · {wcodeDesc(data.wcode)}</div>
                <div>Ẩm {data.hum}% · Gió {Math.round(data.wind)} km/h</div>
              </>
            ) : (
              'Đang tải...'
            )}
          </div>
        </div>
      </div>

      {/* 4-Day Forecast Cards */}
      <div className="relative z-10 grid grid-cols-4 gap-1.5">
        {(data?.forecast || [null, null, null, null]).map((day, idx) => {
          const dObj = day ? new Date(day.date + 'T00:00:00') : null;
          const label = dObj ? `${WDAY_SHORT[dObj.getDay()]} ${dObj.getDate()}` : '--';
          return (
            <div
              key={idx}
              className="bg-white/15 backdrop-blur-xs rounded-[10px] py-1.5 px-1 flex flex-col items-center justify-between"
            >
              <span className="text-[10px] text-white/90 font-medium">{label}</span>
              <div className="my-1">
                {day ? <WeatherIcon code={day.wcode} className="w-5 h-5" /> : <Cloud className="w-4 h-4 opacity-50" />}
              </div>
              <span className="text-[11px] font-bold tabular-nums">
                {day ? `${Math.round(day.tempMax)}°` : '--°'}
              </span>
            </div>
          );
        })}
      </div>
    </div>
  );
};
