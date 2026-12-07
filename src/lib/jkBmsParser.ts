// Direct port of bms_jk_parse.h (JK02_24S / JK02_32S 300-byte cell info frame decoder)

export interface JkData {
  valid: boolean;
  layout: 0 | 1; // 0 = JK02_24S, 1 = JK02_32S
  ncell: number;
  cv: number[]; // mV
  cr: number[]; // mOhm
  vtot: number; // V
  cur: number; // A (+ charging, - discharging)
  t1: number; // C
  t2: number; // C
  tmos: number; // C
  soc: number; // %
  capRem: number; // Ah
  capFull: number; // Ah
  cycCap: number; // Ah
  cycles: number;
  runtime: number; // sec
  err: number;
  balcur: number; // A
  chg: number;
  dsg: number;
  bal: number; // 0 off, 1 chg, 2 dsg
}

function u16(b: Uint8Array, o: number): number {
  return b[o] | (b[o + 1] << 8);
}

function i16(b: Uint8Array, o: number): number {
  const v = u16(b, o);
  return v & 0x8000 ? v - 0x10000 : v;
}

function u32(b: Uint8Array, o: number): number {
  return (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;
}

function i32(b: Uint8Array, o: number): number {
  return b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24);
}

export function jkCrcOk(frame: Uint8Array): boolean {
  if (frame.length < 300) return false;
  let s = 0;
  for (let i = 0; i < 299; i++) s = (s + frame[i]) & 0xff;
  return s === frame[299];
}

function mvOk(v: number): boolean {
  return v >= 5000 && v <= 200000;
}

export function jkParseCell(f: Uint8Array): JkData | null {
  if (f.length < 300) return null;
  if (f[0] !== 0x55 || f[1] !== 0xaa || f[2] !== 0xeb || f[3] !== 0x90 || f[4] !== 0x02) return null;

  let lay: 0 | 1;
  if (mvOk(u32(f, 118)) && f[141] <= 100) lay = 0;
  else if (mvOk(u32(f, 150)) && f[173] <= 100) lay = 1;
  else return null;

  const o = lay ? 32 : 0;
  const cells = lay ? 32 : 24;
  const cv: number[] = [];
  const cr: number[] = [];
  let ncell = 0;

  for (let i = 0; i < cells; i++) {
    const v = u16(f, 6 + 2 * i);
    const r = u16(f, 64 + 2 * i + (lay ? 16 : 0));
    cv.push(v);
    cr.push(r);
    if (v > 0) ncell = i + 1;
  }

  return {
    valid: true,
    layout: lay,
    ncell,
    cv: cv.slice(0, Math.max(ncell, 1)),
    cr: cr.slice(0, Math.max(ncell, 1)),
    vtot: u32(f, 118 + o) * 0.001,
    cur: i32(f, 126 + o) * 0.001,
    t1: i16(f, 130 + o) * 0.1,
    t2: i16(f, 132 + o) * 0.1,
    tmos: i16(f, lay ? 112 : 134) * 0.1,
    err: lay ? u32(f, 134) : u16(f, 136),
    balcur: i16(f, 138 + o) * 0.001,
    bal: f[140 + o],
    soc: f[141 + o],
    capRem: u32(f, 142 + o) * 0.001,
    capFull: u32(f, 146 + o) * 0.001,
    cycles: u32(f, 150 + o),
    cycCap: u32(f, 154 + o) * 0.001,
    runtime: u32(f, 162 + o),
    chg: f[166 + o],
    dsg: f[167 + o],
  };
}

export function jkBuildRequest(cmd: number): Uint8Array {
  const out = new Uint8Array(20);
  out[0] = 0xaa;
  out[1] = 0x55;
  out[2] = 0x90;
  out[3] = 0xeb;
  out[4] = cmd & 0xff;
  let s = 0;
  for (let i = 0; i < 19; i++) s = (s + out[i]) & 0xff;
  out[19] = s;
  return out;
}

export function generateSampleJkFrame(cells = 16, tick = 0): Uint8Array {
  const f = new Uint8Array(300);
  f[0] = 0x55;
  f[1] = 0xaa;
  f[2] = 0xeb;
  f[3] = 0x90;
  f[4] = 0x02;

  let vSum = 0;
  for (let i = 0; i < cells; i++) {
    const jitter = Math.round(Math.sin(tick * 0.35 + i * 0.9) * 6 + (i === 4 ? 12 : i === 11 ? -9 : 0));
    const mv = 3318 + jitter;
    vSum += mv;
    f[6 + 2 * i] = mv & 0xff;
    f[6 + 2 * i + 1] = (mv >> 8) & 0xff;

    const mr = 42 + (i % 5) * 3;
    f[64 + 2 * i] = mr & 0xff;
    f[64 + 2 * i + 1] = (mr >> 8) & 0xff;
  }

  // Total mV at 118
  f[118] = vSum & 0xff;
  f[119] = (vSum >> 8) & 0xff;
  f[120] = (vSum >> 16) & 0xff;
  f[121] = (vSum >> 24) & 0xff;

  // Current mA (+12.4A oscillating slightly)
  const curMa = Math.round(12400 + Math.sin(tick * 0.25) * 850);
  f[126] = curMa & 0xff;
  f[127] = (curMa >> 8) & 0xff;
  f[128] = (curMa >> 16) & 0xff;
  f[129] = (curMa >> 24) & 0xff;

  // Temps * 10
  const writeI16 = (off: number, v: number) => {
    f[off] = v & 0xff;
    f[off + 1] = (v >> 8) & 0xff;
  };
  writeI16(130, 294); // T1 29.4C
  writeI16(132, 301); // T2 30.1C
  writeI16(134, 342); // MOS 34.2C
  writeI16(138, 1250); // Bal cur 1.25A
  f[140] = 1; // Bal chg
  f[141] = 84; // SOC 84%

  const writeU32 = (off: number, v: number) => {
    f[off] = v & 0xff;
    f[off + 1] = (v >> 8) & 0xff;
    f[off + 2] = (v >> 16) & 0xff;
    f[off + 3] = (v >> 24) & 0xff;
  };
  writeU32(142, 84000); // 84.0 Ah rem
  writeU32(146, 100000); // 100.0 Ah full
  writeU32(150, 47); // cycles
  writeU32(154, 4320000); // cyc cap
  writeU32(162, 184320 + tick); // runtime sec
  f[166] = 1; // chg on
  f[167] = 1; // dsg on

  let sum = 0;
  for (let i = 0; i < 299; i++) sum = (sum + f[i]) & 0xff;
  f[299] = sum;
  return f;
}
