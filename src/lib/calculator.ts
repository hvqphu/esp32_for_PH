// Direct port of recursive descent expression parser from calculator.cpp

export function evaluateExpression(expr: string): { ok: true; value: number; formatted: string } | { ok: false } {
  if (!expr.trim()) return { ok: true, value: 0, formatted: '0' };
  let idx = 0;
  let err = false;

  const parseNumber = (): number => {
    let neg = false;
    while (idx < expr.length && (expr[idx] === '-' || expr[idx] === '+')) {
      if (expr[idx] === '-') neg = !neg;
      idx++;
    }
    const rest = expr.slice(idx);
    const match = rest.match(/^(?:\d+\.?\d*|\.\d+)/);
    if (!match) {
      err = true;
      return 0;
    }
    idx += match[0].length;
    const val = Number(match[0]);
    if (!Number.isFinite(val)) {
      err = true;
      return 0;
    }
    return neg ? -val : val;
  };

  const parseTerm = (): number => {
    let v = parseNumber();
    while (!err && idx < expr.length && (expr[idx] === '*' || expr[idx] === '/')) {
      const op = expr[idx++];
      const r = parseNumber();
      if (op === '*') v *= r;
      else {
        if (r === 0) {
          err = true;
          return 0;
        }
        v /= r;
      }
    }
    return v;
  };

  const parseExpr = (): number => {
    let v = parseTerm();
    while (!err && idx < expr.length && (expr[idx] === '+' || expr[idx] === '-')) {
      const op = expr[idx++];
      const r = parseTerm();
      v = op === '+' ? v + r : v - r;
    }
    return v;
  };

  const v = parseExpr();
  if (err || idx !== expr.length || !Number.isFinite(v)) {
    return { ok: false };
  }
  const formatted = Number(v.toPrecision(10)).toString();
  return { ok: true, value: v, formatted };
}

export function toggleLastNumberSign(expr: string): string {
  const n = expr.length;
  let st = n;
  while (st > 0 && /[\d.]/.test(expr[st - 1])) st--;
  if (st > 0 && expr[st - 1] === '-' && (st === 1 || '+-*/'.includes(expr[st - 2]))) {
    return expr.slice(0, st - 1) + expr.slice(st);
  }
  return expr.slice(0, st) + '-' + expr.slice(st);
}
