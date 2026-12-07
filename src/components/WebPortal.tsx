import React, { useState } from 'react';
import { Upload, Trash2, Search, Plus, Radio, Image as ImageIcon, Terminal, CheckCircle2, Cpu } from 'lucide-react';
import { DeviceState } from '../types';

interface WebPortalProps {
  deviceState: DeviceState;
  activeTab: 'upload' | 'boot' | 'radio' | 'log' | 'hw';
  onTabChange: (tab: 'upload' | 'boot' | 'radio' | 'log' | 'hw') => void;
  onRefreshState: () => Promise<void>;
  onReplayBoot: () => void;
}

interface SearchStation {
  name: string;
  url: string;
  bitrate: number;
  country: string;
}

export const WebPortal: React.FC<WebPortalProps> = ({
  deviceState,
  activeTab,
  onTabChange,
  onRefreshState,
  onReplayBoot,
}) => {
  const [statusMsg, setStatusMsg] = useState<string>('');
  const [bootTitle, setBootTitle] = useState(deviceState.bootTitle);
  const [bootTag, setBootTag] = useState(deviceState.bootTag);
  const [radioQ, setRadioQ] = useState('');
  const [radioCC, setRadioCC] = useState('VN');
  const [radioResults, setRadioResults] = useState<SearchStation[]>([]);
  const [searching, setSearching] = useState(false);
  const [manualName, setManualName] = useState('');
  const [manualUrl, setManualUrl] = useState('');

  const handleWallpaperUpload = async (e: React.ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    if (!file) return;
    const reader = new FileReader();
    reader.onload = async () => {
      const dataUrl = reader.result as string;
      const res = await fetch('/api/device/wallpaper', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ dataUrl }),
      });
      if (res.ok) {
        await fetch('/api/device/files', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ name: file.name, size: file.size, type: 'image' }),
        });
        await onRefreshState();
        setStatusMsg('Đã cập nhật ảnh nền Home!');
      }
    };
    reader.readAsDataURL(file);
  };

  const handleDeleteWallpaper = async () => {
    await fetch('/api/device/wallpaper', { method: 'DELETE' });
    await onRefreshState();
    setStatusMsg('Đã xóa ảnh nền Home.');
  };

  const handleBootLogo = async (e: React.ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    if (!file) return;
    const reader = new FileReader();
    reader.onload = async () => {
      await fetch('/api/device/boot', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ bootLogoDataUrl: reader.result as string }),
      });
      await onRefreshState();
      setStatusMsg('Đã đặt logo khởi động mới!');
    };
    reader.readAsDataURL(file);
  };

  const saveBootText = async () => {
    await fetch('/api/device/boot', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ bootTitle, bootTag }),
    });
    await onRefreshState();
    setStatusMsg('Đã lưu chữ màn hình chào!');
  };

  const searchRadio = async () => {
    setSearching(true);
    try {
      const res = await fetch(
        `/api/radio/search?q=${encodeURIComponent(radioQ)}&cc=${encodeURIComponent(radioCC)}`
      );
      if (res.ok) {
        const json = (await res.json()) as { stations: SearchStation[] };
        setRadioResults(json.stations || []);
      }
    } finally {
      setSearching(false);
    }
  };

  const addRadio = async (name: string, url: string) => {
    const res = await fetch('/api/device/radios', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ name, url }),
    });
    if (res.ok) {
      await onRefreshState();
      setStatusMsg(`Đã thêm đài "${name}"`);
    }
  };

  const removeRadio = async (idx: number) => {
    await fetch(`/api/device/radios/${idx}`, { method: 'DELETE' });
    await onRefreshState();
  };

  const removeFile = async (name: string) => {
    await fetch(`/api/device/files/${encodeURIComponent(name)}`, { method: 'DELETE' });
    await onRefreshState();
  };

  return (
    <div className="bg-[#161B22] border border-[#30363D] rounded-2xl overflow-hidden flex flex-col h-full">
      {/* Portal Header */}
      <div className="px-4 py-3 border-b border-[#30363D] flex items-center justify-between bg-[#0D1117]">
        <div>
          <h2 className="text-sm font-semibold text-white">Trang web thiết bị (Web Portal)</h2>
          <p className="text-xs text-[#8B949E]">
            Đồng bộ trực tiếp với màn hình giả lập 3.5&quot; 320×480
          </p>
        </div>
        {statusMsg && (
          <span className="text-xs text-[#3FB950] flex items-center gap-1">
            <CheckCircle2 className="w-3.5 h-3.5" /> {statusMsg}
          </span>
        )}
      </div>

      {/* Tabs */}
      <div className="grid grid-cols-5 border-b border-[#30363D] bg-[#0D1117]/60 text-[11px] font-medium">
        {[
          { id: 'upload' as const, label: 'Tải lên', Icon: Upload },
          { id: 'boot' as const, label: 'Chào', Icon: ImageIcon },
          { id: 'radio' as const, label: 'Radio', Icon: Radio },
          { id: 'hw' as const, label: 'Mạch 3.5"', Icon: Cpu },
          { id: 'log' as const, label: 'Log', Icon: Terminal },
        ].map(({ id, label, Icon }) => (
          <button
            key={id}
            onClick={() => onTabChange(id)}
            className={`py-2.5 px-1 flex items-center justify-center gap-1 border-b-2 transition cursor-pointer ${
              activeTab === id
                ? 'border-[#1F6FEB] text-white bg-[#161B22]'
                : 'border-transparent text-[#8B949E] hover:text-white'
            }`}
          >
            <Icon className="w-3.5 h-3.5 shrink-0" />
            <span className="truncate">{label}</span>
          </button>
        ))}
      </div>

      {/* Body */}
      <div className="p-4 flex-1 overflow-y-auto space-y-4 text-xs">
        {activeTab === 'upload' && (
          <>
            <div className="bg-[#0D1117] border border-[#30363D] rounded-xl p-3 space-y-2.5">
              <div className="font-semibold text-white">Ảnh nền màn hình Home</div>
              <p className="text-[#8B949E]">
                Chọn ảnh từ máy tính để đặt làm nền màn hình Home trên thiết bị.
              </p>
              <div className="flex flex-wrap items-center gap-2">
                <label className="px-3 py-1.5 rounded-lg bg-[#238636] hover:bg-[#2EA043] text-white font-medium cursor-pointer inline-flex items-center gap-1.5">
                  <Upload className="w-3.5 h-3.5" /> Chọn ảnh nền
                  <input type="file" accept="image/*" onChange={handleWallpaperUpload} className="hidden" />
                </label>
                {deviceState.wallpaperDataUrl && (
                  <button
                    onClick={handleDeleteWallpaper}
                    className="px-3 py-1.5 rounded-lg bg-[#30363D] hover:bg-[#DA3633] text-white font-medium cursor-pointer"
                  >
                    Xóa ảnh nền
                  </button>
                )}
              </div>
            </div>

            <div className="bg-[#0D1117] border border-[#30363D] rounded-xl p-3">
              <div className="font-semibold text-white mb-2">Bộ nhớ ảo thiết bị (LittleFS / SD)</div>
              <div className="divide-y divide-[#21262D]">
                {deviceState.files.map((f) => (
                  <div key={f.name} className="py-2 flex items-center justify-between">
                    <div>
                      <div className="text-[#E6EDF3] font-medium">{f.name}</div>
                      <div className="text-[11px] text-[#8B949E]">
                        {(f.size / 1024).toFixed(1)} KB · {f.uploadedAt}
                      </div>
                    </div>
                    <button
                      onClick={() => removeFile(f.name)}
                      className="p-1.5 rounded bg-[#21262D] hover:bg-[#DA3633] text-[#8B949E] hover:text-white cursor-pointer"
                    >
                      <Trash2 className="w-3.5 h-3.5" />
                    </button>
                  </div>
                ))}
              </div>
            </div>
          </>
        )}

        {activeTab === 'boot' && (
          <div className="space-y-3">
            <div className="bg-[#0D1117] border border-[#30363D] rounded-xl p-3 space-y-2.5">
              <div className="font-semibold text-white">Chữ màn hình khởi động</div>
              <input
                type="text"
                maxLength={20}
                value={bootTitle}
                onChange={(e) => setBootTitle(e.target.value)}
                placeholder="Dòng chữ lớn (tối đa 20 ký tự)"
                className="w-full bg-[#161B22] border border-[#30363D] rounded-lg px-3 py-2 text-white outline-none focus:border-[#1F6FEB]"
              />
              <input
                type="text"
                maxLength={36}
                value={bootTag}
                onChange={(e) => setBootTag(e.target.value)}
                placeholder="Dòng chữ nhỏ (tối đa 36 ký tự)"
                className="w-full bg-[#161B22] border border-[#30363D] rounded-lg px-3 py-2 text-white outline-none focus:border-[#1F6FEB]"
              />
              <div className="flex gap-2">
                <button
                  onClick={saveBootText}
                  className="flex-1 py-2 rounded-lg bg-[#238636] hover:bg-[#2EA043] text-white font-medium cursor-pointer"
                >
                  Lưu chữ
                </button>
                <button
                  onClick={onReplayBoot}
                  className="px-3 py-2 rounded-lg bg-[#1F6FEB] hover:bg-[#388BFD] text-white font-medium cursor-pointer"
                >
                  Chạy lại Boot
                </button>
              </div>
            </div>

            <div className="bg-[#0D1117] border border-[#30363D] rounded-xl p-3 space-y-2">
              <div className="font-semibold text-white">Logo khởi động</div>
              <div className="flex items-center gap-2">
                <label className="px-3 py-1.5 rounded-lg bg-[#21262D] hover:bg-[#30363D] text-white cursor-pointer">
                  Tải logo ảnh
                  <input type="file" accept="image/*" onChange={handleBootLogo} className="hidden" />
                </label>
                {deviceState.bootLogoDataUrl && (
                  <button
                    onClick={async () => {
                      await fetch('/api/device/boot', {
                        method: 'POST',
                        headers: { 'Content-Type': 'application/json' },
                        body: JSON.stringify({ bootLogoDataUrl: null }),
                      });
                      await onRefreshState();
                    }}
                    className="px-3 py-1.5 rounded-lg bg-[#30363D] text-white cursor-pointer"
                  >
                    Về logo mặc định
                  </button>
                )}
              </div>
            </div>
          </div>
        )}

        {activeTab === 'radio' && (
          <div className="space-y-3">
            <div className="bg-[#0D1117] border border-[#30363D] rounded-xl p-3 space-y-2">
              <div className="font-semibold text-white">Tìm đài MP3 (radio-browser.info)</div>
              <div className="flex gap-2">
                <input
                  type="text"
                  value={radioQ}
                  onChange={(e) => setRadioQ(e.target.value)}
                  placeholder="Tên đài..."
                  className="flex-1 bg-[#161B22] border border-[#30363D] rounded-lg px-2.5 py-1.5 text-white outline-none"
                />
                <select
                  value={radioCC}
                  onChange={(e) => setRadioCC(e.target.value)}
                  className="bg-[#161B22] border border-[#30363D] rounded-lg px-2 py-1.5 text-white outline-none"
                >
                  <option value="VN">VN</option>
                  <option value="">Tất cả</option>
                  <option value="US">US</option>
                  <option value="JP">JP</option>
                </select>
                <button
                  onClick={searchRadio}
                  disabled={searching}
                  className="px-3 py-1.5 rounded-lg bg-[#1F6FEB] text-white font-medium flex items-center gap-1 cursor-pointer"
                >
                  <Search className="w-3.5 h-3.5" /> {searching ? '...' : 'Tìm'}
                </button>
              </div>
              {radioResults.length > 0 && (
                <div className="max-h-36 overflow-y-auto divide-y divide-[#21262D] border border-[#21262D] rounded-lg">
                  {radioResults.map((s, i) => (
                    <div key={i} className="p-2 flex items-center justify-between gap-2">
                      <div className="truncate">
                        <div className="text-white font-medium truncate">{s.name}</div>
                        <div className="text-[10px] text-[#8B949E]">
                          {s.country} · {s.bitrate} kbps
                        </div>
                      </div>
                      <button
                        onClick={() => addRadio(s.name, s.url)}
                        className="px-2 py-1 rounded bg-[#238636] text-white shrink-0 cursor-pointer"
                      >
                        + Thêm
                      </button>
                    </div>
                  ))}
                </div>
              )}
            </div>

            <div className="bg-[#0D1117] border border-[#30363D] rounded-xl p-3 space-y-2">
              <div className="font-semibold text-white">Thêm thủ công</div>
              <input
                type="text"
                value={manualName}
                onChange={(e) => setManualName(e.target.value)}
                placeholder="Tên đài"
                className="w-full bg-[#161B22] border border-[#30363D] rounded-lg px-2.5 py-1.5 text-white outline-none"
              />
              <input
                type="url"
                value={manualUrl}
                onChange={(e) => setManualUrl(e.target.value)}
                placeholder="URL luồng MP3 (https://...)"
                className="w-full bg-[#161B22] border border-[#30363D] rounded-lg px-2.5 py-1.5 text-white outline-none"
              />
              <button
                onClick={async () => {
                  if (!manualName.trim() || !manualUrl.trim()) return;
                  await addRadio(manualName, manualUrl);
                  setManualName('');
                  setManualUrl('');
                }}
                className="w-full py-1.5 rounded-lg bg-[#238636] text-white font-medium flex items-center justify-center gap-1 cursor-pointer"
              >
                <Plus className="w-3.5 h-3.5" /> Thêm đài
              </button>
            </div>

            <div className="bg-[#0D1117] border border-[#30363D] rounded-xl p-3">
              <div className="font-semibold text-white mb-2">
                Danh sách trên thiết bị ({deviceState.radios.length}/40)
              </div>
              <div className="space-y-1.5">
                {deviceState.radios.map((st, idx) => (
                  <div
                    key={`${st.name}-${idx}`}
                    className="flex items-center justify-between bg-[#161B22] px-2.5 py-1.5 rounded-lg"
                  >
                    <div className="truncate pr-2">
                      <div className="text-white font-medium truncate">{st.name}</div>
                      <div className="text-[10px] text-[#8B949E] truncate">{st.url}</div>
                    </div>
                    <button
                      onClick={() => removeRadio(idx)}
                      className="p-1 text-[#F85149] hover:bg-[#30363D] rounded cursor-pointer"
                    >
                      <Trash2 className="w-3.5 h-3.5" />
                    </button>
                  </div>
                ))}
              </div>
            </div>
          </div>
        )}

        {activeTab === 'hw' && (
          <div className="space-y-3">
            <div className="bg-[#0D1117] border border-[#30363D] rounded-xl p-3 space-y-2">
              <div className="font-semibold text-white">Mạch 3.5&quot; LCD Display (ESP32-S3 320×480)</div>
              <img
                src="/assets/aistudio/image_d54a3dce.png"
                alt="ESP32-S3 3.5 inch 320x480 Capacitive Touch PCB"
                className="w-full rounded-lg border border-[#30363D] object-contain"
              />
              <div className="grid grid-cols-2 gap-1.5 text-[11px] pt-1">
                <div className="bg-[#161B22] rounded p-2">
                  <div className="text-[#8B949E]">Màn hình &amp; Cảm ứng</div>
                  <div className="text-white font-medium">3.5&quot; 320×480 Capacitive</div>
                </div>
                <div className="bg-[#161B22] rounded p-2">
                  <div className="text-[#8B949E]">Cổng I2C mở rộng</div>
                  <div className="text-[#58A6FF] font-mono">SDA: IO38 · SCL: IO39</div>
                </div>
                <div className="bg-[#161B22] rounded p-2">
                  <div className="text-[#8B949E]">GPIO mở rộng</div>
                  <div className="text-[#3FB950] font-mono">IO45 · IO46 (3.3V/GND)</div>
                </div>
                <div className="bg-[#161B22] rounded p-2">
                  <div className="text-[#8B949E]">Âm thanh &amp; Nguồn</div>
                  <div className="text-white font-medium">Amp 8002B · BAT · USB-C</div>
                </div>
              </div>
              <div className="text-[11px] text-[#8B949E] leading-relaxed pt-1">
                Khác biệt chính so với bản 2.8&quot; (320×240): độ phân giải tăng lên <b className="text-white">480×320 / 320×480</b>, chuyển sang <b className="text-white">cảm ứng điện dung (Capacitive Touch)</b>, khuếch đại loa <b className="text-white">8002B</b>, có cổng I2C <b className="text-white">IO38/IO39</b>, chân <b className="text-white">IO45/IO46</b>, khe TF, UART và đèn RGB LED.
              </div>
            </div>
          </div>
        )}

        {activeTab === 'log' && (
          <pre className="bg-[#0D1117] border border-[#30363D] rounded-xl p-3 text-[11px] font-mono text-[#C9D1D9] whitespace-pre-wrap leading-relaxed">
{`# Khoi dong: Smart Display 3.5" Web Edition (ESP32-S3)
0|flash  |OK  |WebStorage + In-Memory Device State
1|psram  |OK  |8192 KB (OPI PSRAM / Browser Heap)
2|display|OK  |3.5" 480x320 / 320x480 Responsive Frame
3|touch  |OK  |Capacitive Touch (Pointer & Keyboard)
4|codec  |OK  |8002B Speaker / Web Audio API
5|i2c    |OK  |Header SDA=IO38 / SCL=IO39
6|gpio   |OK  |Header IO45 / IO46 + RGB LED
7|bmp280 |OK  |Open-Meteo Live Weather Proxy
8|ble    |OK  |JK02_24S/32S Parser + Web Bluetooth
9|wifi   |OK  |HTTPS Node.js / Express Port 3000`}
          </pre>
        )}
      </div>
    </div>
  );
};
