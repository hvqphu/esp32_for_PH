import React, { useCallback, useEffect, useRef, useState } from 'react';
import { ChevronLeft, Volume2, VolumeX, RotateCcw } from 'lucide-react';
import { playSfx } from '../lib/sound';

interface GamesAppProps {
  portrait: boolean;
  volume: number;
  onBack: () => void;
}

type GameId = 'menu' | 'snake' | 'tetris' | 'flappy' | 'g2048';

const GAME_LIST: Array<{ id: Exclude<GameId, 'menu'>; name: string; color: string }> = [
  { id: 'snake', name: 'Rắn săn mồi', color: '#2EA043' },
  { id: 'tetris', name: 'Xếp hình', color: '#1F6FEB' },
  { id: 'flappy', name: 'Chim bay', color: '#D29922' },
  { id: 'g2048', name: '2048', color: '#A371F7' },
];

const TETRO = [0x0f00, 0x6600, 0x4e00, 0x6c00, 0xc600, 0x8e00, 0x2e00];
const TETRO_COL = ['#38BDF8', '#FACC15', '#C084FC', '#4ADE80', '#F87171', '#60A5FA', '#FB923C'];

function rotCw(m: number): number {
  let r = 0;
  for (let y = 0; y < 4; y++) {
    for (let x = 0; x < 4; x++) {
      if (m & (0x8000 >> ((3 - x) * 4 + y))) r |= 0x8000 >> (y * 4 + x);
    }
  }
  return r;
}

export const GamesApp: React.FC<GamesAppProps> = ({ portrait, volume, onBack }) => {
  const [game, setGame] = useState<GameId>('menu');
  const [sndOn, setSndOn] = useState(true);
  const [score, setScore] = useState(0);
  const [bestMap, setBestMap] = useState<Record<string, number>>(() => {
    try {
      return JSON.parse(localStorage.getItem('esp32_games_best') || '{}');
    } catch {
      return {};
    }
  });

  const saveBest = useCallback(
    (g: string, sc: number) => {
      setBestMap((prev) => {
        if (sc <= (prev[g] || 0)) return prev;
        const next = { ...prev, [g]: sc };
        localStorage.setItem('esp32_games_best', JSON.stringify(next));
        playSfx('hi', volume, sndOn);
        return next;
      });
    },
    [sndOn, volume]
  );

  // ---------------- SNAKE ----------------
  const snakeCanvas = useRef<HTMLCanvasElement | null>(null);
  const snakeDirRef = useRef(0); // 0 R, 1 D, 2 L, 3 U
  const snakeNextDirRef = useRef(0);
  const [snakeDead, setSnakeDead] = useState(false);
  const [snakeResetTick, setSnakeResetTick] = useState(0);

  useEffect(() => {
    if (game !== 'snake') return;
    const COLS = 20;
    const ROWS = 14;
    const CS = 14;
    let body = [
      { x: 6, y: 7 },
      { x: 5, y: 7 },
      { x: 4, y: 7 },
    ];
    snakeDirRef.current = 0;
    snakeNextDirRef.current = 0;
    let food = { x: 14, y: 7 };
    let sc = 0;
    let dead = false;
    setScore(0);
    setSnakeDead(false);

    const draw = () => {
      const ctx = snakeCanvas.current?.getContext('2d');
      if (!ctx) return;
      ctx.fillStyle = '#164628';
      ctx.fillRect(0, 0, COLS * CS, ROWS * CS);
      for (let r = 0; r < ROWS; r++) {
        for (let c = r & 1; c < COLS; c += 2) {
          ctx.fillStyle = '#1C5230';
          ctx.fillRect(c * CS, r * CS, CS, CS);
        }
      }
      ctx.fillStyle = '#F03C32';
      ctx.fillRect(food.x * CS + 2, food.y * CS + 2, CS - 4, CS - 4);
      body.forEach((p, idx) => {
        ctx.fillStyle = idx === 0 ? '#FFD650' : idx % 2 ? '#50D26E' : '#3CB45F';
        ctx.fillRect(p.x * CS + 1, p.y * CS + 1, CS - 2, CS - 2);
      });
    };

    const onKey = (e: KeyboardEvent) => {
      const map: Record<string, number> = {
        ArrowRight: 0,
        ArrowDown: 1,
        ArrowLeft: 2,
        ArrowUp: 3,
      };
      if (e.key in map) {
        e.preventDefault();
        const nd = map[e.key];
        if (nd !== (snakeDirRef.current + 2) % 4) snakeNextDirRef.current = nd;
      }
    };
    window.addEventListener('keydown', onKey);
    draw();

    const timer = window.setInterval(() => {
      if (dead) return;
      snakeDirRef.current = snakeNextDirRef.current;
      const dx = [1, 0, -1, 0][snakeDirRef.current];
      const dy = [0, 1, 0, -1][snakeDirRef.current];
      const nx = body[0].x + dx;
      const ny = body[0].y + dy;
      const eat = nx === food.x && ny === food.y;
      if (
        nx < 0 ||
        ny < 0 ||
        nx >= COLS ||
        ny >= ROWS ||
        body.some((p, i) => (eat || i < body.length - 1) && p.x === nx && p.y === ny)
      ) {
        dead = true;
        setSnakeDead(true);
        playSfx('die', volume, sndOn);
        saveBest('snake', sc);
        return;
      }
      body = [{ x: nx, y: ny }, ...body];
      if (eat) {
        sc += 10;
        setScore(sc);
        playSfx('eat', volume, sndOn);
        food = { x: Math.floor(Math.random() * COLS), y: Math.floor(Math.random() * ROWS) };
      } else {
        body.pop();
      }
      draw();
    }, 150);

    return () => {
      window.clearInterval(timer);
      window.removeEventListener('keydown', onKey);
    };
  }, [game, snakeResetTick, sndOn, volume, saveBest]);

  // ---------------- TETRIS ----------------
  const tetrisCanvas = useRef<HTMLCanvasElement | null>(null);
  const tetrisActionRef = useRef<(act: 'l' | 'r' | 'rot' | 'dn') => void>(() => {});
  const [tetrisDead, setTetrisDead] = useState(false);
  const [tetrisResetTick, setTetrisResetTick] = useState(0);

  useEffect(() => {
    if (game !== 'tetris') return;
    const COLS = 10;
    const ROWS = 18;
    const CS = 10;
    const board = Array.from({ length: ROWS }, () => Array(COLS).fill(0));
    let cid = Math.floor(Math.random() * 7);
    let cur = TETRO[cid];
    let px = 3;
    let py = 0;
    let sc = 0;
    let dead = false;
    setScore(0);
    setTetrisDead(false);

    const fits = (m: number, x: number, y: number) => {
      for (let j = 0; j < 4; j++) {
        for (let i = 0; i < 4; i++) {
          if (m & (0x8000 >> (j * 4 + i))) {
            const bx = x + i;
            const by = y + j;
            if (bx < 0 || bx >= COLS || by >= ROWS) return false;
            if (by >= 0 && board[by][bx]) return false;
          }
        }
      }
      return true;
    };

    const draw = () => {
      const ctx = tetrisCanvas.current?.getContext('2d');
      if (!ctx) return;
      ctx.fillStyle = '#0D1117';
      ctx.fillRect(0, 0, COLS * CS, ROWS * CS);
      for (let y = 0; y < ROWS; y++) {
        for (let x = 0; x < COLS; x++) {
          if (board[y][x]) {
            ctx.fillStyle = TETRO_COL[board[y][x] - 1];
            ctx.fillRect(x * CS + 1, y * CS + 1, CS - 2, CS - 2);
          }
        }
      }
      ctx.fillStyle = TETRO_COL[cid];
      for (let j = 0; j < 4; j++) {
        for (let i = 0; i < 4; i++) {
          if (cur & (0x8000 >> (j * 4 + i)) && py + j >= 0) {
            ctx.fillRect((px + i) * CS + 1, (py + j) * CS + 1, CS - 2, CS - 2);
          }
        }
      }
    };

    const lock = () => {
      for (let j = 0; j < 4; j++) {
        for (let i = 0; i < 4; i++) {
          if (cur & (0x8000 >> (j * 4 + i)) && py + j >= 0) {
            board[py + j][px + i] = cid + 1;
          }
        }
      }
      let cleared = 0;
      for (let y = ROWS - 1; y >= 0; y--) {
        if (board[y].every((v) => v > 0)) {
          cleared++;
          board.splice(y, 1);
          board.unshift(Array(COLS).fill(0));
          y++;
        }
      }
      if (cleared) {
        sc += [0, 100, 300, 500, 800][cleared] || 800;
        setScore(sc);
        playSfx('line', volume, sndOn);
      } else {
        playSfx('lock', volume, sndOn);
      }
      cid = Math.floor(Math.random() * 7);
      cur = TETRO[cid];
      px = 3;
      py = 0;
      if (!fits(cur, px, py)) {
        dead = true;
        setTetrisDead(true);
        playSfx('die', volume, sndOn);
        saveBest('tetris', sc);
      }
    };

    tetrisActionRef.current = (act) => {
      if (dead) return;
      if (act === 'l' && fits(cur, px - 1, py)) {
        px--;
        playSfx('tap', volume, sndOn);
      } else if (act === 'r' && fits(cur, px + 1, py)) {
        px++;
        playSfx('tap', volume, sndOn);
      } else if (act === 'rot' && cid !== 1) {
        const r = rotCw(cur);
        for (const k of [0, -1, 1, -2, 2]) {
          if (fits(r, px + k, py)) {
            cur = r;
            px += k;
            playSfx('rot', volume, sndOn);
            break;
          }
        }
      } else if (act === 'dn') {
        if (fits(cur, px, py + 1)) py++;
        else lock();
      }
      draw();
    };

    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'ArrowLeft') tetrisActionRef.current('l');
      else if (e.key === 'ArrowRight') tetrisActionRef.current('r');
      else if (e.key === 'ArrowUp') tetrisActionRef.current('rot');
      else if (e.key === 'ArrowDown') tetrisActionRef.current('dn');
    };
    window.addEventListener('keydown', onKey);
    draw();

    const timer = window.setInterval(() => {
      if (dead) return;
      if (fits(cur, px, py + 1)) py++;
      else lock();
      draw();
    }, 520);

    return () => {
      window.clearInterval(timer);
      window.removeEventListener('keydown', onKey);
    };
  }, [game, tetrisResetTick, sndOn, volume, saveBest]);

  // ---------------- FLAPPY ----------------
  const flappyCanvas = useRef<HTMLCanvasElement | null>(null);
  const flappyJumpRef = useRef<() => void>(() => {});
  const [flappyDead, setFlappyDead] = useState(false);
  const [flappyResetTick, setFlappyResetTick] = useState(0);

  useEffect(() => {
    if (game !== 'flappy') return;
    const W = 260;
    const H = 172;
    let by = 76;
    let vy = 0;
    let pipes = [{ x: 240, gapY: 84, passed: false }];
    let sc = 0;
    let dead = false;
    let started = false;
    setScore(0);
    setFlappyDead(false);

    flappyJumpRef.current = () => {
      if (dead) return;
      started = true;
      vy = -3.4;
      playSfx('flap', volume, sndOn);
    };

    const onKey = (e: KeyboardEvent) => {
      if (e.key === ' ' || e.key === 'ArrowUp') {
        e.preventDefault();
        flappyJumpRef.current();
      }
    };
    window.addEventListener('keydown', onKey);

    const timer = window.setInterval(() => {
      const ctx = flappyCanvas.current?.getContext('2d');
      if (!ctx) return;

      if (started && !dead) {
        vy += 0.22;
        by += vy;
        pipes.forEach((p) => (p.x -= 2));
        if (pipes[pipes.length - 1].x < 140) {
          pipes.push({ x: W + 20, gapY: 46 + Math.random() * 80, passed: false });
        }
        if (pipes[0].x < -30) pipes.shift();

        for (const p of pipes) {
          if (!p.passed && p.x + 24 < 60) {
            p.passed = true;
            sc += 1;
            setScore(sc);
            playSfx('eat', volume, sndOn);
          }
          if (60 + 8 > p.x && 60 - 8 < p.x + 26) {
            if (by - 8 < p.gapY - 28 || by + 8 > p.gapY + 28) {
              dead = true;
            }
          }
        }
        if (by < 8 || by > H - 8) dead = true;
        if (dead) {
          setFlappyDead(true);
          playSfx('die', volume, sndOn);
          saveBest('flappy', sc);
        }
      }

      ctx.fillStyle = '#3B82F6';
      ctx.fillRect(0, 0, W, H);
      ctx.fillStyle = '#15803D';
      for (const p of pipes) {
        ctx.fillRect(p.x, 0, 26, p.gapY - 28);
        ctx.fillRect(p.x, p.gapY + 28, 26, H - (p.gapY + 28));
      }
      ctx.fillStyle = '#FACC15';
      ctx.beginPath();
      ctx.arc(60, by, 8, 0, Math.PI * 2);
      ctx.fill();
    }, 30);

    return () => {
      window.clearInterval(timer);
      window.removeEventListener('keydown', onKey);
    };
  }, [game, flappyResetTick, sndOn, volume, saveBest]);

  // ---------------- 2048 ----------------
  const [grid2048, setGrid2048] = useState<number[]>(() => Array(16).fill(0));
  const init2048 = useCallback(() => {
    const g = Array(16).fill(0);
    const addTile = (arr: number[]) => {
      const empties = arr.map((v, i) => (v === 0 ? i : -1)).filter((i) => i >= 0);
      if (empties.length) {
        const idx = empties[Math.floor(Math.random() * empties.length)];
        arr[idx] = Math.random() < 0.9 ? 2 : 4;
      }
    };
    addTile(g);
    addTile(g);
    setGrid2048(g);
    setScore(0);
  }, []);

  const move2048 = useCallback(
    (dir: 0 | 1 | 2 | 3) => {
      // 0 L, 1 U, 2 R, 3 D
      setGrid2048((prev) => {
        const g = [...prev];
        let gained = 0;
        let moved = false;

        const slideLine = (line: number[]) => {
          const nz = line.filter((v) => v > 0);
          const out: number[] = [];
          for (let i = 0; i < nz.length; i++) {
            if (i + 1 < nz.length && nz[i] === nz[i + 1]) {
              const v = nz[i] * 2;
              gained += v;
              out.push(v);
              i++;
            } else {
              out.push(nz[i]);
            }
          }
          while (out.length < 4) out.push(0);
          return out;
        };

        for (let k = 0; k < 4; k++) {
          const idxs = [0, 1, 2, 3].map((j) => {
            if (dir === 0) return k * 4 + j;
            if (dir === 2) return k * 4 + (3 - j);
            if (dir === 1) return j * 4 + k;
            return (3 - j) * 4 + k;
          });
          const before = idxs.map((id) => g[id]);
          const after = slideLine(before);
          idxs.forEach((id, j) => {
            if (g[id] !== after[j]) moved = true;
            g[id] = after[j];
          });
        }

        if (!moved) return prev;
        const empties = g.map((v, i) => (v === 0 ? i : -1)).filter((i) => i >= 0);
        if (empties.length) {
          g[empties[Math.floor(Math.random() * empties.length)]] = Math.random() < 0.9 ? 2 : 4;
        }
        if (gained > 0) {
          setScore((s) => {
            const ns = s + gained;
            saveBest('g2048', ns);
            return ns;
          });
          playSfx('eat', volume, sndOn);
        } else {
          playSfx('tap', volume, sndOn);
        }
        return g;
      });
    },
    [saveBest, sndOn, volume]
  );

  useEffect(() => {
    if (game !== 'g2048') return;
    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'ArrowLeft') move2048(0);
      else if (e.key === 'ArrowUp') move2048(1);
      else if (e.key === 'ArrowRight') move2048(2);
      else if (e.key === 'ArrowDown') move2048(3);
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [game, move2048]);

  return (
    <div className="w-full h-full bg-[#0D1117] text-[#E6EDF3] pt-[26px] px-2 pb-1.5 flex flex-col select-none">
      {/* Header */}
      <div className="flex items-center justify-between mb-1">
        <button
          onClick={() => (game === 'menu' ? onBack() : setGame('menu'))}
          className="h-[24px] px-2 rounded-full bg-[#161B22] border border-[#30363D] text-[11px] flex items-center gap-0.5 cursor-pointer"
        >
          <ChevronLeft className="w-3.5 h-3.5" /> {game === 'menu' ? 'Back' : 'Menu'}
        </button>

        <div className="text-[11px] font-semibold tabular-nums">
          {game === 'menu'
            ? 'Giải trí'
            : `Điểm: ${score}  (Kỷ lục: ${bestMap[game] || 0})`}
        </div>

        <button
          onClick={() => setSndOn((v) => !v)}
          className="p-1 rounded bg-[#161B22] border border-[#30363D] cursor-pointer"
          title="Âm thanh game"
        >
          {sndOn ? <Volume2 className="w-3.5 h-3.5 text-[#3FB950]" /> : <VolumeX className="w-3.5 h-3.5 text-[#8B949E]" />}
        </button>
      </div>

      {/* Menu */}
      {game === 'menu' && (
        <div className={`flex-1 grid ${portrait ? 'grid-cols-1' : 'grid-cols-2'} gap-2 py-2`}>
          {GAME_LIST.map((g) => (
            <button
              key={g.id}
              onClick={() => {
                setGame(g.id);
                if (g.id === 'g2048') init2048();
              }}
              className="rounded-xl p-3 flex flex-col items-start justify-between text-left text-white cursor-pointer hover:brightness-110 transition"
              style={{ backgroundColor: g.color }}
            >
              <span className="text-[14px] font-bold">{g.name}</span>
              <span className="text-[11px] opacity-90">
                Điểm cao: {bestMap[g.id] || 0}
              </span>
            </button>
          ))}
        </div>
      )}

      {/* Snake */}
      {game === 'snake' && (
        <div className="flex-1 flex flex-col items-center justify-between py-1">
          <div className="relative">
            <canvas
              ref={snakeCanvas}
              width={280}
              height={196}
              className="rounded border border-[#30363D] h-[205px] w-auto"
            />
            {snakeDead && (
              <div
                onClick={() => setSnakeResetTick((t) => t + 1)}
                className="absolute inset-0 bg-black/70 flex flex-col items-center justify-center cursor-pointer"
              >
                <div className="text-[16px] font-bold text-[#FFD650]">Hết game</div>
                <div className="text-[12px] text-white mt-1 flex items-center gap-1">
                  <RotateCcw className="w-3.5 h-3.5" /> Nhấn để chơi lại
                </div>
              </div>
            )}
          </div>
          <div className="flex items-center gap-2.5 mt-1">
            {[
              { lbl: '◀', d: 2 },
              { lbl: '▲', d: 3 },
              { lbl: '▼', d: 1 },
              { lbl: '▶', d: 0 },
            ].map((b) => (
              <button
                key={b.lbl}
                onClick={() => {
                  if (b.d !== (snakeDirRef.current + 2) % 4) snakeNextDirRef.current = b.d;
                }}
                className="w-11 h-8 rounded bg-[#21262D] hover:bg-[#30363D] text-[13px] cursor-pointer"
              >
                {b.lbl}
              </button>
            ))}
          </div>
        </div>
      )}

      {/* Tetris */}
      {game === 'tetris' && (
        <div className="flex-1 flex items-center justify-center gap-4">
          <div className="relative">
            <canvas
              ref={tetrisCanvas}
              width={100}
              height={180}
              className="rounded border border-[#30363D] h-[230px] w-auto"
            />
            {tetrisDead && (
              <div
                onClick={() => setTetrisResetTick((t) => t + 1)}
                className="absolute inset-0 bg-black/75 flex flex-col items-center justify-center cursor-pointer text-center p-1"
              >
                <div className="text-[14px] font-bold text-[#FFD650]">Thua!</div>
                <div className="text-[11px] mt-1">Chơi lại</div>
              </div>
            )}
          </div>
          <div className="grid grid-cols-2 gap-2">
            <button
              onClick={() => tetrisActionRef.current('l')}
              className="w-13 h-13 rounded-lg bg-[#21262D] text-[16px] cursor-pointer"
            >
              ◀
            </button>
            <button
              onClick={() => tetrisActionRef.current('r')}
              className="w-13 h-13 rounded-lg bg-[#21262D] text-[16px] cursor-pointer"
            >
              ▶
            </button>
            <button
              onClick={() => tetrisActionRef.current('rot')}
              className="w-13 h-13 rounded-lg bg-[#1F6FEB] text-[13px] font-bold cursor-pointer"
            >
              Xoay
            </button>
            <button
              onClick={() => tetrisActionRef.current('dn')}
              className="w-13 h-13 rounded-lg bg-[#238636] text-[16px] cursor-pointer"
            >
              ▼
            </button>
          </div>
        </div>
      )}

      {/* Flappy */}
      {game === 'flappy' && (
        <div
          onClick={() => (flappyDead ? setFlappyResetTick((t) => t + 1) : flappyJumpRef.current())}
          className="flex-1 flex flex-col items-center justify-center relative cursor-pointer"
        >
          <canvas
            ref={flappyCanvas}
            width={260}
            height={172}
            className="rounded border border-[#30363D] w-full max-w-[360px]"
          />
          {flappyDead && (
            <div className="absolute inset-0 bg-black/60 flex flex-col items-center justify-center">
              <div className="text-[18px] font-bold text-[#FFD650]">Hết game</div>
              <div className="text-[12px]">Chạm để chơi lại</div>
            </div>
          )}
        </div>
      )}

      {/* 2048 */}
      {game === 'g2048' && (
        <div className={`flex-1 flex ${portrait ? 'flex-col' : 'flex-row'} items-center justify-center gap-3`}>
          <div className="grid grid-cols-4 gap-1.5 bg-[#161B22] p-2 rounded-lg">
            {grid2048.map((v, i) => (
              <div
                key={i}
                className="w-[46px] h-[46px] rounded flex items-center justify-center text-[13px] font-bold"
                style={{
                  backgroundColor:
                    v === 0
                      ? '#21262D'
                      : v <= 4
                      ? '#30363D'
                      : v <= 16
                      ? '#D29922'
                      : v <= 64
                      ? '#DA3633'
                      : '#238636',
                }}
              >
                {v || ''}
              </div>
            ))}
          </div>
          <div className="grid grid-cols-2 gap-1.5">
            <button onClick={() => move2048(1)} className="col-span-2 h-9 rounded bg-[#21262D] cursor-pointer">▲</button>
            <button onClick={() => move2048(0)} className="w-11 h-9 rounded bg-[#21262D] cursor-pointer">◀</button>
            <button onClick={() => move2048(2)} className="w-11 h-9 rounded bg-[#21262D] cursor-pointer">▶</button>
            <button onClick={() => move2048(3)} className="col-span-2 h-9 rounded bg-[#21262D] cursor-pointer">▼</button>
          </div>
        </div>
      )}
    </div>
  );
};
