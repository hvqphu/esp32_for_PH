import React, { useEffect, useState } from 'react';
import { ChevronLeft, Clock, Timer, Hourglass, Bell, Play, Pause, Square, Plus, Trash2, Check, X } from 'lucide-react';
import { AlarmItem } from '../types';
import { solarToLunar } from '../lib/lunar';

interface TimerAppProps {
  portrait: boolean;
  onBack: () => void;
  alarms: AlarmItem[];
  onChangeAlarms: (alarms: AlarmItem[]) => void;
  onTriggerRing: (title: string, sub: string) => void;
}

const WD_FULL = ['Chủ nhật', 'Thứ hai', 'Thứ ba', 'Thứ tư', 'Thứ năm', 'Thứ sáu', 'Thứ bảy'];

export const TimerApp: React.FC<TimerAppProps> = ({
  portrait,
  onBack,
  alarms,
  onChangeAlarms,
  onTriggerRing,
}) => {
  const [tab, setTab] = useState<0 | 1 | 2 | 3>(0);
  const [now, setNow] = useState(() => new Date());

  // Stopwatch
  const [swRunning, setSwRunning] = useState(false);
  const [swAccMs, setSwAccMs] = useState(0);
  const [swStartMs, setSwStartMs] = useState(0);

  // Countdown
  const [cdH, setCdH] = useState(0);
  const [cdM, setCdM] = useState(1);
  const [cdS, setCdS] = useState(0);
  const [cdActive, setCdActive] = useState(false);
  const [cdRunning, setCdRunning] = useState(false);
  const [cdRemainMs, setCdRemainMs] = useState(0);
  const [cdEndMs, setCdEndMs] = useState(0);

  // Alarm dialog
  const [dlgOpen, setDlgOpen] = useState(false);
  const [editIdx, setEditIdx] = useState<number>(-1);
  const [alH, setAlH] = useState(7);
  const [alM, setAlM] = useState(0);
  const [alDaily, setAlDaily] = useState(true);

  useEffect(() => {
    const id = window.setInterval(() => {
      const t = Date.now();
      setNow(new Date(t));
      if (cdRunning && t >= cdEndMs) {
        setCdRunning(false);
        setCdActive(false);
        setCdRemainMs(0);
        onTriggerRing('Hết giờ!', 'Đếm ngược đã kết thúc');
      }
    }, 50);
    return () => window.clearInterval(id);
  }, [cdRunning, cdEndMs, onTriggerRing]);

  const swMs = swAccMs + (swRunning ? Date.now() - swStartMs : 0);
  const swFmt = `${String(Math.floor(swMs / 60000) % 100).padStart(2, '0')}:${String(
    Math.floor(swMs / 1000) % 60
  ).padStart(2, '0')}.${String(Math.floor(swMs / 10) % 100).padStart(2, '0')}`;

  const cdLeftMs = cdActive ? (cdRunning ? Math.max(0, cdEndMs - Date.now()) : cdRemainMs) : 0;
  const cdTotalSec = Math.ceil(cdLeftMs / 1000);
  const cdFmt = `${String(Math.floor(cdTotalSec / 3600)).padStart(2, '0')}:${String(
    Math.floor((cdTotalSec % 3600) / 60)
  ).padStart(2, '0')}:${String(cdTotalSec % 60).padStart(2, '0')}`;

  const lunar = solarToLunar(now.getDate(), now.getMonth() + 1, now.getFullYear());

  const openAlarmDlg = (idx: number) => {
    setEditIdx(idx);
    if (idx >= 0 && alarms[idx]) {
      setAlH(alarms[idx].hour);
      setAlM(alarms[idx].minute);
      setAlDaily(alarms[idx].daily);
    } else {
      setAlH(7);
      setAlM(0);
      setAlDaily(true);
    }
    setDlgOpen(true);
  };

  const saveAlarm = () => {
    const item: AlarmItem = {
      id: editIdx >= 0 ? alarms[editIdx].id : `${Date.now()}`,
      hour: alH,
      minute: alM,
      enabled: true,
      daily: alDaily,
    };
    const next = [...alarms];
    if (editIdx >= 0) next[editIdx] = item;
    else if (next.length < 5) next.push(item);
    onChangeAlarms(next);
    setDlgOpen(false);
  };

  const deleteAlarm = () => {
    if (editIdx >= 0) {
      onChangeAlarms(alarms.filter((_, i) => i !== editIdx));
    }
    setDlgOpen(false);
  };

  return (
    <div className="relative w-full h-full bg-[#0B0F14] text-[#F0F6FC] pt-[26px] px-2 pb-2 flex flex-col select-none">
      {/* Top Bar */}
      <div className="flex items-center justify-between mb-1">
        <button
          onClick={onBack}
          className="h-[26px] px-2 rounded-full bg-[#161B22] border border-[#30363D] text-[11px] flex items-center gap-0.5 cursor-pointer"
        >
          <ChevronLeft className="w-3.5 h-3.5" /> Back
        </button>

        <div className={`flex items-center ${portrait ? 'gap-1.5' : 'gap-4'}`}>
          {[
            { id: 0 as const, Icon: Clock, title: 'Đồng hồ' },
            { id: 1 as const, Icon: Timer, title: 'Bấm giờ' },
            { id: 2 as const, Icon: Hourglass, title: 'Đếm ngược' },
            { id: 3 as const, Icon: Bell, title: 'Báo thức' },
          ].map(({ id, Icon, title }) => (
            <button
              key={id}
              onClick={() => setTab(id)}
              title={title}
              className={`w-[32px] h-[32px] rounded-full flex items-center justify-center transition cursor-pointer ${
                tab === id ? 'bg-[#2F81F7] text-white' : 'text-[#8B949E] hover:bg-[#161B22]'
              }`}
            >
              <Icon className="w-4 h-4" />
            </button>
          ))}
        </div>
      </div>

      {/* Tab 0: Clock + Lunar */}
      {tab === 0 && (
        <div className="flex-1 flex flex-col items-center justify-center text-center">
          <div className="text-[40px] font-bold tracking-wider tabular-nums leading-none">
            {String(now.getHours()).padStart(2, '0')}:
            {String(now.getMinutes()).padStart(2, '0')}:
            {String(now.getSeconds()).padStart(2, '0')}
          </div>
          <div className="text-[14px] text-[#8B949E] mt-3">
            Dương lịch: {String(now.getDate()).padStart(2, '0')}/
            {String(now.getMonth() + 1).padStart(2, '0')}/{now.getFullYear()}
          </div>
          <div className="text-[14px] text-[#2F81F7] font-medium mt-1.5">
            Âm lịch: {String(lunar.day).padStart(2, '0')}/
            {String(lunar.month).padStart(2, '0')}/{lunar.year} ({WD_FULL[now.getDay()]})
          </div>
        </div>
      )}

      {/* Tab 1: Stopwatch */}
      {tab === 1 && (
        <div className="flex-1 flex flex-col items-center justify-between py-4">
          <div className="text-[40px] font-bold tabular-nums mt-2">{swFmt}</div>
          <div className="flex items-center gap-5">
            <button
              onClick={() => {
                setSwRunning(false);
                setSwAccMs(0);
              }}
              className="w-[42px] h-[42px] rounded-full bg-[#161B22] text-[#8B949E] flex items-center justify-center cursor-pointer"
              title="Đặt lại"
            >
              <Square className="w-4 h-4" />
            </button>
            <button
              onClick={() => {
                if (swRunning) {
                  setSwAccMs((a) => a + (Date.now() - swStartMs));
                  setSwRunning(false);
                } else {
                  setSwStartMs(Date.now());
                  setSwRunning(true);
                }
              }}
              className="w-[56px] h-[56px] rounded-full bg-white text-[#2F81F7] flex items-center justify-center cursor-pointer shadow-lg"
            >
              {swRunning ? <Pause className="w-6 h-6" /> : <Play className="w-6 h-6 ml-0.5" />}
            </button>
          </div>
        </div>
      )}

      {/* Tab 2: Countdown */}
      {tab === 2 && (
        <div className="flex-1 flex flex-col items-center justify-between py-2">
          {!cdActive ? (
            <div className="flex items-center gap-2 mt-4">
              {[
                { label: 'Giờ', val: cdH, max: 23, set: setCdH },
                { label: 'Phút', val: cdM, max: 59, set: setCdM },
                { label: 'Giây', val: cdS, max: 59, set: setCdS },
              ].map((item, idx) => (
                <React.Fragment key={item.label}>
                  {idx > 0 && <span className="text-[22px] text-[#8B949E] font-bold">:</span>}
                  <div className="flex flex-col items-center">
                    <button
                      onClick={() => item.set((v) => (v + 1) % (item.max + 1))}
                      className="text-[11px] text-[#8B949E] hover:text-white px-2 cursor-pointer"
                    >
                      ▲
                    </button>
                    <div className="w-[54px] h-[44px] bg-[#21262D] rounded-[10px] flex items-center justify-center text-[22px] font-bold tabular-nums">
                      {String(item.val).padStart(2, '0')}
                    </div>
                    <button
                      onClick={() => item.set((v) => (v - 1 + item.max + 1) % (item.max + 1))}
                      className="text-[11px] text-[#8B949E] hover:text-white px-2 cursor-pointer"
                    >
                      ▼
                    </button>
                  </div>
                </React.Fragment>
              ))}
            </div>
          ) : (
            <div className="text-[38px] font-bold tabular-nums mt-6">{cdFmt}</div>
          )}

          <div className="flex items-center gap-5 mb-1">
            {cdActive && (
              <button
                onClick={() => {
                  setCdActive(false);
                  setCdRunning(false);
                }}
                className="w-[42px] h-[42px] rounded-full bg-[#161B22] text-[#8B949E] flex items-center justify-center cursor-pointer"
              >
                <Square className="w-4 h-4" />
              </button>
            )}
            <button
              onClick={() => {
                if (!cdActive) {
                  const total = cdH * 3600 + cdM * 60 + cdS;
                  if (total <= 0) return;
                  setCdRemainMs(total * 1000);
                  setCdEndMs(Date.now() + total * 1000);
                  setCdActive(true);
                  setCdRunning(true);
                } else if (cdRunning) {
                  setCdRemainMs(Math.max(0, cdEndMs - Date.now()));
                  setCdRunning(false);
                } else {
                  setCdEndMs(Date.now() + cdRemainMs);
                  setCdRunning(true);
                }
              }}
              className="w-[56px] h-[56px] rounded-full bg-white text-[#2F81F7] flex items-center justify-center cursor-pointer shadow-lg"
            >
              {cdRunning ? <Pause className="w-6 h-6" /> : <Play className="w-6 h-6 ml-0.5" />}
            </button>
          </div>
        </div>
      )}

      {/* Tab 3: Alarms */}
      {tab === 3 && (
        <div className="flex-1 flex flex-col justify-between overflow-hidden">
          <div className="flex-1 overflow-y-auto no-scrollbar space-y-1.5 py-1">
            {alarms.length === 0 ? (
              <div className="text-center text-[12px] text-[#8B949E] mt-8">
                Chưa có báo thức.
                <br />
                Nhấn + để thêm.
              </div>
            ) : (
              alarms.map((a, idx) => (
                <div
                  key={a.id}
                  onClick={() => openAlarmDlg(idx)}
                  className="h-[44px] bg-[#161B22] rounded-[12px] px-3 flex items-center justify-between cursor-pointer"
                >
                  <div>
                    <span
                      className={`text-[20px] font-bold tabular-nums ${
                        a.enabled ? 'text-[#F0F6FC]' : 'text-[#6E7681]'
                      }`}
                    >
                      {String(a.hour).padStart(2, '0')}:{String(a.minute).padStart(2, '0')}
                    </span>
                    <span className="text-[11px] text-[#8B949E] ml-2">
                      {a.daily ? 'Mỗi ngày' : 'Một lần'}
                    </span>
                  </div>
                  <input
                    type="checkbox"
                    checked={a.enabled}
                    onClick={(e) => e.stopPropagation()}
                    onChange={(e) => {
                      const next = [...alarms];
                      next[idx] = { ...a, enabled: e.target.checked };
                      onChangeAlarms(next);
                    }}
                    className="w-4 h-4 accent-[#2F81F7] cursor-pointer"
                  />
                </div>
              ))
            )}
          </div>

          {alarms.length < 5 && (
            <button
              onClick={() => openAlarmDlg(-1)}
              className="w-[40px] h-[40px] rounded-full bg-white text-[#2F81F7] flex items-center justify-center mx-auto cursor-pointer shadow"
            >
              <Plus className="w-5 h-5" />
            </button>
          )}
        </div>
      )}

      {/* Alarm Editor Overlay */}
      {dlgOpen && (
        <div className="absolute inset-0 top-[24px] bg-[#161B22] z-20 p-3 flex flex-col justify-between">
          <div className="flex items-center justify-center gap-3 mt-1">
            <select
              value={alH}
              onChange={(e) => setAlH(Number(e.target.value))}
              className="bg-[#21262D] text-white text-[22px] font-bold px-3 py-2 rounded-lg"
            >
              {Array.from({ length: 24 }, (_, i) => (
                <option key={i} value={i}>
                  {String(i).padStart(2, '0')}
                </option>
              ))}
            </select>
            <span className="text-[22px] font-bold">:</span>
            <select
              value={alM}
              onChange={(e) => setAlM(Number(e.target.value))}
              className="bg-[#21262D] text-white text-[22px] font-bold px-3 py-2 rounded-lg"
            >
              {Array.from({ length: 60 }, (_, i) => (
                <option key={i} value={i}>
                  {String(i).padStart(2, '0')}
                </option>
              ))}
            </select>
          </div>

          <label className="flex items-center justify-between px-2 py-2 bg-[#21262D] rounded-lg text-[13px]">
            <span>Lặp lại mỗi ngày</span>
            <input
              type="checkbox"
              checked={alDaily}
              onChange={(e) => setAlDaily(e.target.checked)}
              className="w-4 h-4 accent-[#2F81F7]"
            />
          </label>

          <div className="flex items-center justify-between gap-2">
            <button
              onClick={() => setDlgOpen(false)}
              className="w-9 h-9 rounded-full bg-[#30363D] flex items-center justify-center cursor-pointer"
            >
              <X className="w-4 h-4" />
            </button>
            {editIdx >= 0 && (
              <button
                onClick={deleteAlarm}
                className="w-9 h-9 rounded-full bg-[#30363D] text-[#F85149] flex items-center justify-center cursor-pointer"
              >
                <Trash2 className="w-4 h-4" />
              </button>
            )}
            <button
              onClick={saveAlarm}
              className="flex-1 h-9 rounded-full bg-[#2F81F7] text-white text-[13px] font-medium flex items-center justify-center gap-1 cursor-pointer"
            >
              <Check className="w-4 h-4" /> Xong
            </button>
          </div>
        </div>
      )}
    </div>
  );
};
