import { useEffect, useRef } from "react";
import type { RefObject } from "react";
import { LIMIT, MAX_SPEED, RED_FRACTION } from "../lib/trace";
import { BAD, OK, WARN } from "./contract";

interface Props {
  speedRef: RefObject<number>;
  /** Round mode with the mouse captured: the crosshair stays in the middle of the screen. */
  centered?: boolean;
}

// Over these the crosshair turns white, so it stays visible on the green buttons.
const UI = "a, button, input, select, textarea, label, [role='button'], [tabindex]";

export default function Crosshair({ speedRef, centered = false }: Props) {
  const root = useRef<HTMLDivElement>(null);
  const centeredRef = useRef(centered);
  centeredRef.current = centered;
  const label = useRef<HTMLSpanElement>(null);

  useEffect(() => {
    if (!window.matchMedia("(pointer: fine)").matches) return;
    document.documentElement.classList.add("insane-cursor");
    const el = root.current;
    if (!el) return;
    let x = -100;
    let y = -100;
    let raf = 0;

    const onMove = (e: PointerEvent) => {
      x = e.clientX;
      y = e.clientY;
      el.classList.add("on");
      const target = e.target instanceof Element ? e.target : null;
      // The console has the system cursor; everywhere else the crosshair.
      el.classList.toggle("gone", target?.closest(".console") != null);
      el.classList.toggle("ui", target?.closest(UI) != null);
    };
    // Only when the pointer leaves the window, not when it crosses between elements.
    const onOut = (e: MouseEvent) => {
      if (e.relatedTarget) return;
      el.classList.remove("on");
    };

    const loop = () => {
      const speed = speedRef.current;
      if (centeredRef.current) {
        x = window.innerWidth / 2;
        y = window.innerHeight / 2;
        el.classList.add("on");
        el.classList.remove("gone", "ui");
      }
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
    window.addEventListener("pointerdown", onMove, { passive: true });
    window.addEventListener("mouseout", onOut);
    return () => {
      cancelAnimationFrame(raf);
      window.removeEventListener("pointermove", onMove);
      window.removeEventListener("pointerdown", onMove);
      window.removeEventListener("mouseout", onOut);
      document.documentElement.classList.remove("insane-cursor");
    };
  }, [speedRef]);

  return (
    <div ref={root} className="xhair" aria-hidden="true">
      <i className="t" />
      <i className="r" />
      <i className="b" />
      <i className="l" />
      <i className="dot" />
      <span ref={label} />
    </div>
  );
}
