import React, { useEffect, useRef, useState } from 'react';
import { ChevronLeft, Mic, AudioLines } from 'lucide-react';

interface VisualizerAppProps {
  onBack: () => void;
}

export const VisualizerApp: React.FC<VisualizerAppProps> = ({ onBack }) => {
  const [bars, setBars] = useState<number[]>(() => Array(20).fill(12));
  const [micActive, setMicActive] = useState(false);
  const [status, setStatus] = useState('Chế độ sóng mẫu (nhấn MIC để thu thật)');
  const streamRef = useRef<MediaStream | null>(null);
  const rafRef = useRef<number>(0);

  const stopMic = () => {
    if (rafRef.current) cancelAnimationFrame(rafRef.current);
    if (streamRef.current) {
      streamRef.current.getTracks().forEach((t) => t.stop());
      streamRef.current = null;
    }
    setMicActive(false);
  };

  useEffect(() => {
    if (micActive) return;
    let phase = 0;
    const id = window.setInterval(() => {
      phase += 0.25;
      setBars(
        Array.from({ length: 20 }, (_, i) =>
          Math.round(14 + Math.abs(Math.sin(phase + i * 0.45)) * 75)
        )
      );
    }, 60);
    return () => window.clearInterval(id);
  }, [micActive]);

  useEffect(() => stopMic, []);

  const toggleMic = async () => {
    if (micActive) {
      stopMic();
      setStatus('Chế độ sóng mẫu');
      return;
    }
    try {
      const stream = await navigator.mediaDevices.getUserMedia({ audio: true });
      streamRef.current = stream;
      const ctx = new AudioContext();
      const src = ctx.createMediaStreamSource(stream);
      const analyser = ctx.createAnalyser();
      analyser.fftSize = 64;
      src.connect(analyser);
      const data = new Uint8Array(analyser.frequencyBinCount);
      setMicActive(true);
      setStatus('Đang thu micro thực tế');

      const loop = () => {
        analyser.getByteFrequencyData(data);
        const next: number[] = [];
        for (let i = 0; i < 20; i++) {
          const v = data[i] || 0;
          next.push(Math.max(8, Math.round((v / 255) * 100)));
        }
        setBars(next);
        rafRef.current = requestAnimationFrame(loop);
      };
      rafRef.current = requestAnimationFrame(loop);
    } catch {
      setStatus('Không có quyền Micro — giữ chế độ mẫu');
    }
  };

  return (
    <div className="w-full h-full bg-[#0B0F14] text-white pt-[26px] px-2 pb-2 flex flex-col justify-between select-none">
      <div className="flex items-center justify-between">
        <button
          onClick={onBack}
          className="h-[24px] px-2 rounded-full bg-[#161B22] border border-[#30363D] text-[11px] flex items-center gap-0.5 cursor-pointer"
        >
          <ChevronLeft className="w-3.5 h-3.5" /> Back
        </button>
        <span className="text-[12px] font-semibold flex items-center gap-1">
          <AudioLines className="w-3.5 h-3.5 text-[#BF8700]" /> Nhảy nhạc
        </span>
        <button
          onClick={toggleMic}
          className={`h-[24px] px-2 rounded-full text-[11px] flex items-center gap-1 cursor-pointer ${
            micActive ? 'bg-[#3FB950] text-black font-semibold' : 'bg-[#21262D] text-white'
          }`}
        >
          <Mic className="w-3 h-3" /> {micActive ? 'Tắt' : 'MIC'}
        </button>
      </div>

      <div className="flex-1 flex items-end justify-between gap-1 px-1 py-3">
        {bars.map((h, i) => (
          <div key={i} className="flex-1 h-full flex items-end">
            <div
              className="w-full rounded-t transition-all duration-75"
              style={{
                height: `${h}%`,
                background:
                  h > 75
                    ? 'linear-gradient(to top, #238636, #E3B341, #F85149)'
                    : 'linear-gradient(to top, #1F6FEB, #58A6FF)',
              }}
            />
          </div>
        ))}
      </div>

      <div className="text-[10px] text-center text-[#8B949E]">{status}</div>
    </div>
  );
};
