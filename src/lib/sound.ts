// Web Audio API square-wave synthesizer replicating games.cpp & timer.cpp 16kHz beeps

let audioCtx: AudioContext | null = null;

function getCtx(): AudioContext | null {
  if (typeof window === 'undefined') return null;
  if (!audioCtx) {
    const Ctor = window.AudioContext || (window as unknown as { webkitAudioContext?: typeof AudioContext }).webkitAudioContext;
    if (Ctor) audioCtx = new Ctor();
  }
  if (audioCtx && audioCtx.state === 'suspended') {
    audioCtx.resume().catch(() => {});
  }
  return audioCtx;
}

export type SfxId = 'tap' | 'rot' | 'eat' | 'die' | 'hi' | 'line' | 'lock' | 'brick' | 'paddle' | 'flap' | 'alarm';

const NOTES: Record<SfxId, Array<[number, number]>> = {
  tap: [[880, 22]],
  rot: [[1100, 25]],
  eat: [[660, 40], [990, 60]],
  die: [[440, 90], [330, 90], [220, 170]],
  hi: [[523, 90], [659, 90], [784, 90], [1047, 220]],
  line: [[784, 50], [988, 50], [1175, 100]],
  lock: [[180, 40]],
  brick: [[1200, 25]],
  paddle: [[500, 30]],
  flap: [[600, 18], [900, 24]],
  alarm: [[1000, 120], [0, 80], [1000, 120], [0, 80], [1000, 120]],
};

export function playSfx(id: SfxId, volumePercent = 70, enabled = true) {
  if (!enabled || volumePercent <= 0) return;
  const ctx = getCtx();
  if (!ctx) return;

  const seq = NOTES[id];
  const gainLevel = Math.min(0.18, (volumePercent / 100) * 0.14);
  let t = ctx.currentTime;

  for (const [freq, ms] of seq) {
    const dur = ms / 1000;
    if (freq > 0) {
      const osc = ctx.createOscillator();
      const gain = ctx.createGain();
      osc.type = 'square';
      osc.frequency.setValueAtTime(freq, t);
      gain.gain.setValueAtTime(gainLevel, t);
      gain.gain.exponentialRampToValueAtTime(0.001, t + dur);
      osc.connect(gain);
      gain.connect(ctx.destination);
      osc.start(t);
      osc.stop(t + dur);
    }
    t += dur;
  }
}
