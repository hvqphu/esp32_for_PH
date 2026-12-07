import React, { useEffect, useRef, useState } from 'react';
import { ChevronLeft, Bluetooth, Activity, Code2 } from 'lucide-react';
import {
  JkData,
  generateSampleJkFrame,
  jkBuildRequest,
  jkCrcOk,
  jkParseCell,
} from '../lib/jkBmsParser';

interface BmsAppProps {
  portrait: boolean;
  onBack: () => void;
}

export const BmsApp: React.FC<BmsAppProps> = ({ portrait, onBack }) => {
  const [data, setData] = useState<JkData | null>(() => jkParseCell(generateSampleJkFrame(16, 0)));
  const [mode, setMode] = useState<'sim' | 'ble' | 'hex'>('sim');
  const [bleStatus, setBleStatus] = useState<string>('Mô phỏng JK02_24S (16S LiFePO4)');
  const [hexInput, setHexInput] = useState('');
  const [hexError, setHexError] = useState<string | null>(null);
  const tickRef = useRef(0);

  useEffect(() => {
    if (mode !== 'sim') return;
    const id = window.setInterval(() => {
      tickRef.current += 1;
      const frame = generateSampleJkFrame(16, tickRef.current);
      const parsed = jkParseCell(frame);
      if (parsed) setData(parsed);
    }, 1000);
    return () => window.clearInterval(id);
  }, [mode]);

  const connectWebBluetooth = async () => {
    const nav = navigator as Navigator & {
      bluetooth?: {
        requestDevice: (opts: unknown) => Promise<{
          name?: string;
          gatt?: {
            connect: () => Promise<{
              getPrimaryService: (uuid: number) => Promise<{
                getCharacteristics: () => Promise<
                  Array<{
                    properties: { notify: boolean; write: boolean; writeWithoutResponse: boolean };
                    startNotifications: () => Promise<void>;
                    addEventListener: (ev: string, cb: (e: Event) => void) => void;
                    writeValue: (val: BufferSource) => Promise<void>;
                  }>
                >;
              }>;
            }>;
          };
        }>;
      };
    };

    if (!nav.bluetooth) {
      setBleStatus('Trình duyệt không hỗ trợ Web Bluetooth — dùng Mô phỏng');
      return;
    }

    try {
      setBleStatus('Đang quét BLE (0xFFE0)...');
      const dev = await nav.bluetooth.requestDevice({
        filters: [{ namePrefix: 'JK' }, { services: [0xffe0] }],
        optionalServices: [0xffe0],
      });
      setBleStatus(`Đang kết nối ${dev.name || 'JK BMS'}...`);
      const server = await dev.gatt?.connect();
      if (!server) throw new Error('GATT failed');
      const svc = await server.getPrimaryService(0xffe0);
      const chars = await svc.getCharacteristics();

      let rxBuf: Uint8Array = new Uint8Array(0);
      for (const ch of chars) {
        if (ch.properties.notify) {
          await ch.startNotifications();
          ch.addEventListener('characteristicvaluechanged', (ev: Event) => {
            const target = ev.target as unknown as { value?: DataView };
            if (!target.value) return;
            const chunk = new Uint8Array(target.value.buffer);
            if (
              chunk.length >= 4 &&
              chunk[0] === 0x55 &&
              chunk[1] === 0xaa &&
              chunk[2] === 0xeb &&
              chunk[3] === 0x90
            ) {
              rxBuf = chunk;
            } else {
              const merged = new Uint8Array(rxBuf.length + chunk.length);
              merged.set(rxBuf);
              merged.set(chunk, rxBuf.length);
              rxBuf = merged;
            }
            if (rxBuf.length >= 300) {
              const frame = rxBuf.slice(0, 300);
              if (jkCrcOk(frame)) {
                const parsed = jkParseCell(frame);
                if (parsed) {
                  setMode('ble');
                  setData(parsed);
                  setBleStatus(`BLE OK: ${dev.name || 'JK BMS'}`);
                }
              }
              rxBuf = new Uint8Array(0);
            }
          });
        }
        if (ch.properties.write || ch.properties.writeWithoutResponse) {
          const req = jkBuildRequest(0x96);
          await ch.writeValue(new Uint8Array(req.buffer as ArrayBuffer));
        }
      }
    } catch {
      setBleStatus('Đã hủy / lỗi BLE — quay lại Mô phỏng');
      setMode('sim');
    }
  };

  const decodeHexFrame = () => {
    const clean = hexInput.replace(/[^0-9a-fA-F]/g, '');
    if (clean.length < 600) {
      setHexError('Cần đủ 300 byte (600 ký tự hex) khung 0x55 0xAA 0xEB 0x90 0x02...');
      return;
    }
    const bytes = new Uint8Array(300);
    for (let i = 0; i < 300; i++) {
      bytes[i] = parseInt(clean.slice(i * 2, i * 2 + 2), 16);
    }
    if (!jkCrcOk(bytes)) {
      setHexError('Sai CRC byte cuối (byte[299])');
      return;
    }
    const parsed = jkParseCell(bytes);
    if (!parsed) {
      setHexError('Không phải khung JK02 cell info hợp lệ');
      return;
    }
    setHexError(null);
    setMode('hex');
    setData(parsed);
    setBleStatus('Giải mã từ khung Hex');
  };

  const cells = data?.cv || [];
  const minMv = cells.length ? Math.min(...cells) : 0;
  const maxMv = cells.length ? Math.max(...cells) : 0;
  const deltaMv = maxMv - minMv;

  return (
    <div className="w-full h-full bg-[#0B0F14] text-[#F0F6FC] pt-[26px] px-2 pb-1.5 flex flex-col overflow-hidden select-none">
      {/* Header */}
      <div className="flex items-center justify-between gap-1 mb-1">
        <button
          onClick={onBack}
          className="h-[24px] px-2 rounded-full bg-[#161B22] border border-[#30363D] text-[11px] flex items-center gap-0.5 cursor-pointer"
        >
          <ChevronLeft className="w-3.5 h-3.5" /> Back
        </button>

        <div className="flex items-center gap-1">
          <button
            onClick={() => {
              setMode('sim');
              setBleStatus('Mô phỏng JK02_24S (16S)');
            }}
            className={`px-1.5 py-0.5 rounded text-[10px] flex items-center gap-0.5 cursor-pointer ${
              mode === 'sim' ? 'bg-[#238636] text-white' : 'bg-[#21262D] text-[#8B949E]'
            }`}
          >
            <Activity className="w-3 h-3" /> Sim
          </button>
          <button
            onClick={connectWebBluetooth}
            className={`px-1.5 py-0.5 rounded text-[10px] flex items-center gap-0.5 cursor-pointer ${
              mode === 'ble' ? 'bg-[#1F6FEB] text-white' : 'bg-[#21262D] text-[#8B949E]'
            }`}
          >
            <Bluetooth className="w-3 h-3" /> BLE
          </button>
          <button
            onClick={() => setMode((m) => (m === 'hex' ? 'sim' : 'hex'))}
            className={`px-1.5 py-0.5 rounded text-[10px] flex items-center gap-0.5 cursor-pointer ${
              mode === 'hex' ? 'bg-[#8957E5] text-white' : 'bg-[#21262D] text-[#8B949E]'
            }`}
          >
            <Code2 className="w-3 h-3" /> Hex
          </button>
        </div>
      </div>

      <div className="text-[10px] text-[#8B949E] truncate mb-1">{bleStatus}</div>

      {mode === 'hex' ? (
        <div className="flex-1 flex flex-col gap-1.5">
          <textarea
            value={hexInput}
            onChange={(e) => setHexInput(e.target.value)}
            placeholder="Dán 300 byte hex JK BMS (55 AA EB 90 02 ...)"
            className="flex-1 bg-[#161B22] border border-[#30363D] rounded p-1.5 text-[10px] font-mono text-[#E6EDF3] resize-none outline-none"
          />
          {hexError && <div className="text-[10px] text-[#F85149]">{hexError}</div>}
          <button
            onClick={decodeHexFrame}
            className="h-7 rounded bg-[#238636] text-white text-[11px] font-medium cursor-pointer"
          >
            Giải mã khung JK02 (300B)
          </button>
        </div>
      ) : (
        data && (
          <div className="flex-1 flex flex-col justify-between overflow-hidden">
            {/* Summary Row */}
            <div className={`grid ${portrait ? 'grid-cols-2' : 'grid-cols-4'} gap-1`}>
              <div className="bg-[#161B22] rounded-md px-2 py-1">
                <div className="text-[9px] text-[#8B949E]">Tổng áp / SOC</div>
                <div className="text-[13px] font-bold text-[#3FB950] tabular-nums">
                  {data.vtot.toFixed(2)}V · {data.soc}%
                </div>
              </div>
              <div className="bg-[#161B22] rounded-md px-2 py-1">
                <div className="text-[9px] text-[#8B949E]">Dòng điện</div>
                <div
                  className={`text-[13px] font-bold tabular-nums ${
                    data.cur >= 0 ? 'text-[#58A6FF]' : 'text-[#F85149]'
                  }`}
                >
                  {data.cur >= 0 ? '+' : ''}
                  {data.cur.toFixed(1)}A
                </div>
              </div>
              <div className="bg-[#161B22] rounded-md px-2 py-1">
                <div className="text-[9px] text-[#8B949E]">Lệch cell</div>
                <div className="text-[13px] font-bold text-[#E3B341] tabular-nums">
                  {deltaMv} mV
                </div>
              </div>
              <div className="bg-[#161B22] rounded-md px-2 py-1">
                <div className="text-[9px] text-[#8B949E]">MOS / Nhiệt</div>
                <div className="text-[11px] font-semibold tabular-nums">
                  <span className={data.chg ? 'text-[#3FB950]' : 'text-[#6E7681]'}>C</span>/
                  <span className={data.dsg ? 'text-[#3FB950]' : 'text-[#6E7681]'}>X</span> ·{' '}
                  {data.t1.toFixed(0)}°C
                </div>
              </div>
            </div>

            {/* Cell Voltage Bars */}
            <div className="flex-1 mt-1 bg-[#121820] border border-[#222B36] rounded-md p-1.5 overflow-y-auto no-scrollbar">
              <div className="grid grid-cols-4 gap-1">
                {data.cv.map((mv, i) => {
                  const pct = Math.max(10, Math.min(100, ((mv - 2800) / (3650 - 2800)) * 100));
                  const isMin = mv === minMv;
                  const isMax = mv === maxMv;
                  return (
                    <div key={i} className="bg-[#161B22] rounded px-1 py-0.5">
                      <div className="flex items-center justify-between text-[9px]">
                        <span className="text-[#8B949E]">C{i + 1}</span>
                        <span
                          className={`font-semibold tabular-nums ${
                            isMax ? 'text-[#58A6FF]' : isMin ? 'text-[#E3B341]' : 'text-white'
                          }`}
                        >
                          {(mv / 1000).toFixed(3)}
                        </span>
                      </div>
                      <div className="h-[3px] bg-[#21262D] rounded-full overflow-hidden mt-0.5">
                        <div
                          className="h-full"
                          style={{
                            width: `${pct}%`,
                            backgroundColor: isMax ? '#58A6FF' : isMin ? '#E3B341' : '#2EA043',
                          }}
                        />
                      </div>
                    </div>
                  );
                })}
              </div>
            </div>

            <div className="text-[9px] text-[#8B949E] flex justify-between mt-1 px-0.5 tabular-nums">
              <span>Min: {(minMv / 1000).toFixed(3)}V · Max: {(maxMv / 1000).toFixed(3)}V</span>
              <span>
                {data.capRem.toFixed(1)}/{data.capFull.toFixed(0)}Ah · {data.cycles} cyc
              </span>
            </div>
          </div>
        )
      )}
    </div>
  );
};
