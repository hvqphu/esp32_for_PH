import React, { useEffect, useRef, useState } from 'react';
import { ChevronLeft, Play, Pause, Radio as RadioIcon } from 'lucide-react';
import { RadioStation } from '../types';

interface RadioAppProps {
  radios: RadioStation[];
  volume: number;
  onBack: () => void;
}

export const RadioApp: React.FC<RadioAppProps> = ({ radios, volume, onBack }) => {
  const [selectedIdx, setSelectedIdx] = useState<number>(0);
  const [playing, setPlaying] = useState(false);
  const [status, setStatus] = useState('Chọn đài để phát MP3');
  const audioRef = useRef<HTMLAudioElement | null>(null);

  useEffect(() => {
    if (audioRef.current) {
      audioRef.current.volume = Math.max(0, Math.min(1, volume / 100));
    }
  }, [volume]);

  useEffect(() => {
    return () => {
      if (audioRef.current) {
        audioRef.current.pause();
        audioRef.current.src = '';
      }
    };
  }, []);

  const togglePlay = (idx = selectedIdx) => {
    const station = radios[idx];
    if (!station) return;
    if (!audioRef.current) {
      audioRef.current = new Audio();
      audioRef.current.crossOrigin = 'anonymous';
    }
    const audio = audioRef.current;

    if (playing && idx === selectedIdx) {
      audio.pause();
      setPlaying(false);
      setStatus('Đã tạm dừng');
      return;
    }

    setSelectedIdx(idx);
    audio.src = station.url;
    audio.volume = Math.max(0, Math.min(1, volume / 100));
    setStatus(`Đang kết nối ${station.name}...`);
    audio
      .play()
      .then(() => {
        setPlaying(true);
        setStatus(`Đang phát: ${station.name}`);
      })
      .catch(() => {
        setPlaying(false);
        setStatus('Không phát được luồng này (CORS/HTTP)');
      });
  };

  return (
    <div className="w-full h-full bg-[#0D1117] text-[#E6EDF3] pt-[26px] px-2 pb-2 flex flex-col select-none">
      <div className="flex items-center justify-between mb-1.5">
        <button
          onClick={onBack}
          className="h-[24px] px-2 rounded-full bg-[#161B22] border border-[#30363D] text-[11px] flex items-center gap-0.5 cursor-pointer"
        >
          <ChevronLeft className="w-3.5 h-3.5" /> Back
        </button>
        <span className="text-[12px] font-semibold flex items-center gap-1">
          <RadioIcon className="w-3.5 h-3.5 text-[#E5534B]" /> Radio
        </span>
        <button
          onClick={() => togglePlay(selectedIdx)}
          className="h-[24px] px-2.5 rounded-full bg-[#E5534B] text-white text-[11px] flex items-center gap-1 cursor-pointer"
        >
          {playing ? <Pause className="w-3 h-3" /> : <Play className="w-3 h-3" />}
          {playing ? 'Dừng' : 'Phát'}
        </button>
      </div>

      <div className="text-[10px] text-[#8B949E] mb-1.5 truncate">{status}</div>

      <div className="flex-1 overflow-y-auto no-scrollbar space-y-1">
        {radios.length === 0 ? (
          <div className="text-[12px] text-[#8B949E] text-center mt-8">
            Chưa có đài nào. Thêm ở Trang web thiết bị → Radio.
          </div>
        ) : (
          radios.map((st, idx) => {
            const active = idx === selectedIdx && playing;
            return (
              <div
                key={`${st.name}-${idx}`}
                onClick={() => togglePlay(idx)}
                className={`px-2.5 py-2 rounded-lg flex items-center justify-between cursor-pointer transition ${
                  idx === selectedIdx
                    ? 'bg-[#21262D] border border-[#E5534B]/60'
                    : 'bg-[#161B22] border border-transparent hover:border-[#30363D]'
                }`}
              >
                <div className="truncate pr-2">
                  <div className="text-[12px] font-medium truncate">{st.name}</div>
                  <div className="text-[9px] text-[#8B949E] truncate">{st.url}</div>
                </div>
                <span className={`text-[10px] font-bold shrink-0 ${active ? 'text-[#3FB950]' : 'text-[#8B949E]'}`}>
                  {active ? 'LIVE' : '▶'}
                </span>
              </div>
            );
          })
        )}
      </div>
    </div>
  );
};
