import { useEffect, useRef } from "react";
import type { RefObject } from "react";
import { LIMIT, MAX_SPEED, RED_FRACTION } from "../lib/trace";
import { BAD, OK, WARN } from "./contract";

// The cursor is a crosshair that spreads with mouse speed, read as u/s: under the AK-47's limit it is green.
// 4 px of mouse travel per unit, so a calm hand is accurate and a flick is not.
const PX_PER_UNIT = 4;

interface Props {
  speedRef: RefObject<number>;
  hot: boolean;
  hidden: boolean;
}

export default function Crosshair({ speedRef, hot, hidden }: Props) {
  const root = useRef<HTMLDivElement>(null);
  const label = useRef<HTMLSpanElement>(null);

  useEffect(() => {
    if (!window.matchMedia("(pointer: fine)").matches) return;
    document.documentElement.classList.add("insane-cursor");
    const el = root.current;
    if (!el) return;
    let x = -100;
    let y = -100;
    let lastX = x;
    let lastY = y;
    let lastT = performance.now();
    let speed = 0;
    let raf = 0;
    let shown = false;

    const onMove = (e: PointerEvent) => {
      x = e.clientX;
      y = e.clientY;
      if (!shown) {
        shown = true;
        lastX = x;
        lastY = y;
        el.classList.add("on");
      }
    };
    const onLeave = () => {
      shown = false;
      el.classList.remove("on");
    };

    const loop = (now: number) => {
      const dt = Math.max(1, now - lastT);
      const px = Math.hypot(x - lastX, y - lastY);
      const instant = Math.min(260, ((px / dt) * 1000) / PX_PER_UNIT);
      // Rise fast, settle like a player decelerating.
      speed += (instant - speed) * (instant > speed ? 0.5 : 0.12);
      if (speed < 0.5) speed = 0;
      speedRef.current = speed;
      lastX = x;
      lastY = y;
      lastT = now;

      const gap = 5 + (speed / MAX_SPEED) * 26;
      const color = speed < LIMIT ? OK : speed >= MAX_SPEED * RED_FRACTION ? BAD : WARN;
      el.style.setProperty("transform", `translate3d(${x}px, ${y}px, 0)`);
      el.style.setProperty("--gap", `${gap}px`);
      el.style.setProperty("--xc", color);
      if (label.current) label.current.textContent = `${Math.round(speed)} u/s`;
      raf = requestAnimationFrame(loop);
    };
    raf = requestAnimationFrame(loop);
    window.addEventListener("pointermove", onMove, { passive: true });
    document.addEventListener("pointerleave", onLeave);
    return () => {
      cancelAnimationFrame(raf);
      window.removeEventListener("pointermove", onMove);
      document.removeEventListener("pointerleave", onLeave);
      document.documentElement.classList.remove("insane-cursor");
    };
  }, [speedRef]);

  return (
    <div ref={root} className={`xhair${hot ? " hot" : ""}${hidden ? " gone" : ""}`} aria-hidden="true">
      <i className="t" />
      <i className="r" />
      <i className="b" />
      <i className="l" />
      <i className="dot" />
      <span ref={label} />
    </div>
  );
}
