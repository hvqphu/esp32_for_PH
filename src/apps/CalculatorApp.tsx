import React, { useState } from 'react';
import { ChevronLeft } from 'lucide-react';
import { evaluateExpression, toggleLastNumberSign } from '../lib/calculator';

interface CalculatorAppProps {
  portrait: boolean;
  onBack: () => void;
}

const BTNS_LANDSCAPE = [
  '7', '8', '9', '/', 'C',
  '4', '5', '6', '*', '<',
  '1', '2', '3', '-', '+/-',
  '0', '.', '+', '=',
];

const BTNS_PORTRAIT_TOP = ['+/-', '<', 'C'];
const BTNS_PORTRAIT_GRID = [
  '1', '2', '3', '+',
  '4', '5', '6', '-',
  '7', '8', '9', '*',
  '0', '.', '=', '/',
];

export const CalculatorApp: React.FC<CalculatorAppProps> = ({ portrait, onBack }) => {
  const [expr, setExpr] = useState('');
  const [display, setDisplay] = useState('0');
  const [justEvaluated, setJustEvaluated] = useState(false);

  const handleInput = (txt: string) => {
    if (txt === 'C') {
      setExpr('');
      setDisplay('0');
      setJustEvaluated(false);
      return;
    }
    if (txt === '<') {
      const next = expr.slice(0, -1);
      setExpr(next);
      setDisplay(next || '0');
      setJustEvaluated(false);
      return;
    }
    if (txt === '=') {
      const res = evaluateExpression(expr);
      if (res.ok) {
        setExpr(res.formatted);
        setDisplay(res.formatted);
        setJustEvaluated(true);
      } else {
        setExpr('');
        setDisplay('Lỗi');
        setJustEvaluated(false);
      }
      return;
    }
    if (txt === '+/-') {
      const next = toggleLastNumberSign(expr);
      setExpr(next);
      setDisplay(next || '0');
      return;
    }

    const isOp = txt.length === 1 && '+-*/'.includes(txt);
    const base = justEvaluated && !isOp ? '' : expr;
    setJustEvaluated(false);
    if (base.length < 24) {
      const next = base + txt;
      setExpr(next);
      setDisplay(next);
    }
  };

  const getBtnClass = (label: string) => {
    if (label === '=') return 'bg-[#238636] hover:bg-[#2EA043] text-white';
    if (label === 'C') return 'bg-[#DA3633] hover:bg-[#F85149] text-white';
    if ('/*-+'.includes(label) && label.length === 1) {
      return 'bg-[#30363D] hover:bg-[#484F58] text-white';
    }
    return 'bg-[#1F6FEB] hover:bg-[#388BFD] text-white';
  };

  return (
    <div className="w-full h-full bg-[#0D1117] text-[#E6EDF3] pt-[28px] px-2 pb-2 flex flex-col select-none">
      {/* Header + Display */}
      <div className="flex items-center justify-between gap-2 mb-1">
        <button
          onClick={onBack}
          className="h-[28px] px-2 rounded-md bg-[#1F6FEB] text-white text-[11px] font-medium flex items-center gap-0.5 shrink-0 cursor-pointer"
        >
          <ChevronLeft className="w-3.5 h-3.5" />
          Back
        </button>
        {!portrait && (
          <div className="text-right text-[20px] font-semibold text-white truncate flex-1 pr-1 tabular-nums">
            {display}
          </div>
        )}
      </div>

      {portrait && (
        <div className="text-right text-[24px] font-semibold text-white truncate px-1 my-1 tabular-nums">
          {display}
        </div>
      )}

      {/* Keypad */}
      {portrait ? (
        <div className="flex-1 flex flex-col gap-1.5 mt-1">
          <div className="grid grid-cols-3 gap-1.5">
            {BTNS_PORTRAIT_TOP.map((b) => (
              <button
                key={b}
                onClick={() => handleInput(b)}
                className={`h-[34px] rounded-md font-semibold text-[15px] cursor-pointer active:scale-95 transition ${getBtnClass(b)}`}
              >
                {b}
              </button>
            ))}
          </div>
          <div className="grid grid-cols-4 gap-1.5 flex-1">
            {BTNS_PORTRAIT_GRID.map((b) => (
              <button
                key={b}
                onClick={() => handleInput(b)}
                className={`rounded-md font-semibold text-[16px] cursor-pointer active:scale-95 transition ${getBtnClass(b)}`}
              >
                {b}
              </button>
            ))}
          </div>
        </div>
      ) : (
        <div className="grid grid-cols-5 gap-1.5 flex-1 mt-1">
          {BTNS_LANDSCAPE.map((b) => (
            <button
              key={b}
              onClick={() => handleInput(b)}
              className={`${
                b === '=' ? 'col-span-2' : ''
              } rounded-md font-semibold text-[15px] cursor-pointer active:scale-95 transition ${getBtnClass(b)}`}
            >
              {b}
            </button>
          ))}
        </div>
      )}
    </div>
  );
};
