import { useCallback, useEffect, useRef, useState } from "react";
import { BUTTONS, FIRST, KEYS, LIMIT, MAX_SPEED, accurateSpeed, judge, speedAt, timingText } from "../lib/trace";
import { BAD, DEFAULT_VOLUME, GOLD, OK, WARN } from "./contract";
import type { AudioEngine, SceneHandle } from "./contract";
import Console, { commandHelp } from "./Console";
import Crosshair from "./Crosshair";
import { local, session } from "../lib/storage";
import { DEFAULT_SENSITIVITY, HIT_DAMAGE, MAX_SENSITIVITY, MIN_SENSITIVITY, RoundGame } from "./round/game";
import type { FirstShot, Mode } from "./round/game";
import RoundHud from "./round/RoundHud";
import { PLAY } from "../panorama/site";

const SHOT = judge(0); // stopped 31 ms before
const SHOT_TICK = 195303; // KSCERATO's shot, FURIA vs NaVi, Nuke, round 22 (trace.ts)
const ROUND_MS = 100; // 600 rounds a minute
const MAG = 30;
const RELOAD_MS = 2400;
const POSTURE_MS = 3 * 60 * 1000; // on the page this long, once a visit
const CONTEXT_WAIT_MS = 5000; // a lost WebGL context this long, with the tab in view: a return link instead
// Where each round of a spray goes, in px at 900 px tall, relative to the crosshair: up for the first ten,
// then a sway left and right. Our own pattern, in the spirit of a rifle's.
const RECOIL: [number, number][] = [
  [0, 0], [0, -9], [1, -21], [-1, -35], [2, -50], [3, -66], [1, -81], [-2, -95], [-6, -107], [-13, -116],
  [-21, -121], [-29, -123], [-24, -127], [-12, -129], [3, -131], [17, -131], [30, -128], [38, -126], [31, -130],
  [18, -133], [4, -135], [-10, -134], [-21, -132], [-27, -134], [-17, -136], [-3, -137], [11, -136], [24, -134],
  [31, -135], [26, -137],
];
const SENSITIVITY_KEY = "cope-sensitivity";
const VOLUME_KEY = "cope-volume";
const RAW_KEY = "cope-raw-input";
// Chrome's raw input on macOS reports a small fraction of the movement, so there it starts off.
const MAC = typeof navigator !== "undefined" && /^Mac/.test(navigator.platform);
const SPIKE = 600; // pixels in one event, without raw input
const KONAMI = ["ArrowUp", "ArrowUp", "ArrowDown", "ArrowDown", "ArrowLeft", "ArrowRight", "ArrowLeft", "ArrowRight", "b", "a"];

interface Feed {
  id: number;
  who: string;
  team: "ct" | "t";
  what: string;
  color: string;
  own?: boolean;
}

const BAGUETTE_FEED: Omit<Feed, "id"> = { who: "YOU", team: "t", what: "BAGUETTE · 0 u/s", color: GOLD };
const SHEET_FEED: Omit<Feed, "id"> = { who: "ME IF I HAVE TO FILL ANOTHER SHEET", team: "t", what: "SPREADSHEET", color: "#f2f2f2" };
const ANSWER_FEED: Omit<Feed, "id"> = { who: "PANEL", team: "ct", what: `? = ${timingText(SHOT)}`, color: OK };

function releaseMouse() {
  if (document.pointerLockElement) document.exitPointerLock();
}

function prefersReducedMotion() {
  return typeof window !== "undefined" && window.matchMedia("(prefers-reduced-motion: reduce)").matches;
}

export default function Insane({ mode }: { mode: Mode }) {
  const [unavailable, setUnavailable] = useState(false);
  const onLost = useCallback(() => setUnavailable(true), []);
  return unavailable ? (
    <p className="static-hero">WebGL connection lost. <a href={PLAY}>Back to games</a></p>
  ) : <Live mode={mode} onLost={onLost} />;
}

function Live({ mode, onLost }: { mode: Mode; onLost: () => void }) {
  const reduced = useRef(prefersReducedMotion());
  const [sound, setSound] = useState<"waiting" | "on" | "off">("waiting");
  // The visitor's last volume above 0, or the default. 0 is a mute, which keeps it.
  const [volume, setVolume] = useState(() => {
    const saved = Number(local.get(VOLUME_KEY));
    return saved > 0 && saved <= 1 ? saved : DEFAULT_VOLUME;
  });
  const volumeRef = useRef(volume);
  const [consoleOpen, setConsoleOpen] = useState(false);
  const consoleOpenRef = useRef(false);
  consoleOpenRef.current = consoleOpen;
  const [chaos, setChaos] = useState(false);
  const [noclip, setNoclip] = useState(false);
  const flying = useRef(false);
  flying.current = noclip;
  const flight = useRef({ keys: new Set<string>(), dx: 0, dy: 0 });
  const [feed, setFeed] = useState<Feed[]>([]);
  const [boom, setBoom] = useState(false);
  const [roundLoaded, setRoundLoaded] = useState(false);
  const [webgl, setWebgl] = useState(true);
  const [lost, setLost] = useState(false);
  const [hidden, setHidden] = useState(() => document.hidden);
  const hiddenRef = useRef(hidden);
  hiddenRef.current = hidden;

  const canvasRef = useRef<HTMLCanvasElement>(null);
  const scene = useRef<SceneHandle | null>(null);
  const audio = useRef<AudioEngine | null>(null);
  const pointerSpeed = useRef(0); // in "u/s", from the crosshair
  const konami = useRef<string[]>([]);
  const ids = useRef(0);
  const baguetteAt = useRef(0);
  const [posture, setPosture] = useState(false);
  const pushFeed = useCallback(
    (entry: Omit<Feed, "id">) => setFeed((f) => [...f, { ...entry, id: ++ids.current }].slice(-5)),
    [],
  );

  // Round mode: the rules live in RoundGame; React re-renders when it says something changed.
  const [roundVersion, setRoundVersion] = useState(0);
  const [hurt, setHurt] = useState(0);
  const [aiming, setAiming] = useState(false);
  const [paused, setPaused] = useState(false);
  const [verdict, setVerdict] = useState<{ id: number; text: string; ok: boolean } | null>(null);
  // Without pointer lock (refused, or not offered) the mouse still turns the view, from its movement.
  const lockFailed = useRef(false);
  // Raw mouse counts (unadjustedMovement), or the system's pointer movement with its speed and acceleration.
  const raw = useRef(false);
  const [rawShown, setRawShown] = useState<boolean | null>(null);
  const [rawWanted, setRawWanted] = useState(() => {
    const saved = local.get(RAW_KEY);
    return saved === null ? !MAC : saved === "1";
  });
  const rawWantedRef = useRef(rawWanted);
  const [, setSensitivity] = useState(DEFAULT_SENSITIVITY);
  const game = useRef<RoundGame | null>(null);
  if (!game.current) {
    game.current = new RoundGame({
      judged: (shot: FirstShot) => {
        const j = shot.judgement!;
        pushFeed(
          j.accurate
            ? { who: "PANEL", team: "ct", what: `ACCURATE · ${timingText(j)}`, color: OK }
            : { who: "PANEL", team: "t", what: `MOVING · ${Math.round(shot.speed)} u/s · ${timingText(j)}`, color: WARN },
        );
      },
      changed: () => setRoundVersion((v) => v + 1),
      ended: (ending) => {
        scene.current?.setRound("off");
        releaseMouse();
        if (game.current) game.current.aiming = false;
        setAiming(false);
        if (ending === "exploded") {
          audio.current?.slam();
          audio.current?.flashbang();
          scene.current?.fire();
          setBoom(true);
          window.setTimeout(() => setBoom(false), 3200);
        } else if (ending === "defused") {
          audio.current?.radio();
          pushFeed({ who: "YOU", team: "ct", what: "DEFUSED THE BOMB", color: OK, own: true });
        }
      },
      beep: () => audio.current?.beep(),
    });
    game.current.mode = mode;
    const saved = Number(local.get(SENSITIVITY_KEY));
    game.current.sensitivity = saved > 0 ? saved : DEFAULT_SENSITIVITY;
  }

  // Sound: created at once, unlocked by the first gesture.
  const unlock = useCallback(async () => {
    const a = audio.current;
    if (!a || a.unlocked) return;
    await a.unlock();
    a.ambient("reveal");
    setSound("on");
  }, []);

  useEffect(() => {
    let alive = true;
    import("./audio").then(({ createAudio }) => {
      if (!alive) return;
      audio.current = createAudio();
      audio.current.volume = volumeRef.current;
      audio.current.setAway(hiddenRef.current);
    });
    return () => {
      alive = false;
      audio.current?.dispose();
    };
  }, []);

  useEffect(() => {
    const onVisibility = () => setHidden(document.hidden);
    document.addEventListener("visibilitychange", onVisibility);
    return () => document.removeEventListener("visibilitychange", onVisibility);
  }, []);
  useEffect(() => audio.current?.setAway(hidden), [hidden]);

  // A lost WebGL context: the poster while three.js waits for it, a return link if it doesn't come back.
  useEffect(() => {
    if (!lost || hidden) return;
    const t = setTimeout(onLost, CONTEXT_WAIT_MS);
    return () => clearTimeout(t);
  }, [lost, hidden, onLost]);

  // Load the courtyard once the lobby has painted.
  useEffect(() => {
    const canvas = canvasRef.current;
    if (!canvas) return;
    let alive = true;
    let handle: SceneHandle | null = null;
    const onResize = () => handle?.resize(window.innerWidth, window.innerHeight);
    import("./scene")
      .then(({ createScene }) => {
        if (!alive) return;
        handle = createScene(canvas, {
          reducedMotion: reduced.current,
          round: true,
          onContext: (ok) => setLost(!ok),
          onEnemyFire: (hit) => {
            const g = game.current;
            if (!g || g.status !== "live") return;
            audio.current?.gunshot();
            if (!hit) return;
            g.enemyFire(true);
            setHurt((n) => n + 1);
            pushFeed({ who: "CUTOUT", team: "t", what: g.mode === "rush" ? "HIT · COMBO RESET" : `HIT YOU · -${HIT_DAMAGE}`, color: BAD });
          },
        });
        scene.current = handle;
        setRoundLoaded(true);
        handle.setStage("reveal");
        onResize();
        window.addEventListener("resize", onResize);
      })
      .catch(() => setWebgl(false));
    return () => {
      alive = false;
      window.removeEventListener("resize", onResize);
      handle?.dispose();
      scene.current = null;
    };
  }, []);

  useEffect(() => {
    document.documentElement.classList.add("insane-live");
    return () => document.documentElement.classList.remove("insane-live");
  }, []);

  useEffect(() => scene.current?.setChaos(chaos), [chaos]);
  useEffect(() => scene.current?.setNoclip(noclip ? flight.current : null), [noclip]);

  useEffect(() => {
    if (!noclip || consoleOpen) return;
    const input = flight.current;
    const release = () => {
      input.keys.clear();
      input.dx = input.dy = 0;
    };
    const down = (e: KeyboardEvent) => {
      if (e.ctrlKey || e.metaKey || e.altKey) return;
      if (/^(Key[WASDQ]|Space|ShiftLeft|Arrow(Up|Down|Left|Right))$/.test(e.code)) {
        e.preventDefault();
        input.keys.add(e.code);
      }
    };
    const up = (e: KeyboardEvent) => input.keys.delete(e.code);
    window.addEventListener("keydown", down);
    window.addEventListener("keyup", up);
    window.addEventListener("blur", release);
    return () => {
      release();
      window.removeEventListener("keydown", down);
      window.removeEventListener("keyup", up);
      window.removeEventListener("blur", release);
    };
  }, [noclip, consoleOpen]);

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key === "`" || e.key === "~" || e.key === "^") {
        e.preventDefault();
        void unlock();
        setConsoleOpen((o) => !o);
        return;
      }
      if (consoleOpen) return;
      if (flying.current) {
        if (e.key === "Escape") setNoclip(false);
        return;
      }
      const target = e.target as HTMLElement | null;
      if (target && /^(INPUT|TEXTAREA|SELECT)$/.test(target.tagName)) return;

      konami.current = [...konami.current, e.key].slice(-KONAMI.length);
      if (konami.current.join() === KONAMI.join()) {
        konami.current = [];
        void unlock();
        audio.current?.flashbang();
        setChaos((c) => !c);
      }

      const k = e.key.toLowerCase();
      if (k === "m") toggleSoundRef.current();
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, [consoleOpen, unlock]);

  // Pointer → scene parallax.
  useEffect(() => {
    const onMove = (e: PointerEvent) => {
      scene.current?.setPointer((e.clientX / window.innerWidth) * 2 - 1, 1 - (e.clientY / window.innerHeight) * 2);
    };
    window.addEventListener("pointermove", onMove, { passive: true });
    return () => window.removeEventListener("pointermove", onMove);
  }, []);

  // Hover ticks on the sections' links and buttons.
  useEffect(() => {
    let last: Element | null = null;
    const onOver = (e: PointerEvent) => {
      const el = (e.target as Element | null)?.closest("[data-sfx='hover'], .cs-btn, .cs-btn-ghost");
      if (el && el !== last) audio.current?.hover();
      last = el ?? null;
    };
    document.addEventListener("pointerover", onOver, { passive: true });
    return () => document.removeEventListener("pointerover", onOver);
  }, []);

  // Posture check: a radio line after a few minutes on the page, once a visit. Hidden time doesn't count.
  const postureCheck = useCallback(() => {
    audio.current?.radio();
    setPosture(true);
  }, []);
  const postureLeft = useRef(POSTURE_MS);
  useEffect(() => {
    if (hidden || session.get("cope-posture")) return;
    const from = performance.now();
    const timer = window.setTimeout(() => {
      session.set("cope-posture", "done");
      postureCheck();
    }, postureLeft.current);
    return () => {
      window.clearTimeout(timer);
      postureLeft.current = Math.max(0, postureLeft.current - (performance.now() - from));
    };
  }, [postureCheck, hidden]);
  useEffect(() => {
    if (!posture) return;
    const timer = window.setTimeout(() => setPosture(false), 9000);
    return () => window.clearTimeout(timer);
  }, [posture]);

  const spray = useRef<{ timer: number; round: number } | null>(null);
  const [ammo, setAmmo] = useState(MAG);
  const ammoRef = useRef(MAG);
  const [reloading, setReloading] = useState(false);
  const reloadTimer = useRef(0);
  const reloadingRef = useRef(false);

  const reload = useCallback(() => {
    if (reloadingRef.current || ammoRef.current === MAG) return;
    reloadingRef.current = true;
    setReloading(true);
    audio.current?.click();
    reloadTimer.current = window.setTimeout(() => {
      ammoRef.current = MAG;
      setAmmo(MAG);
      reloadingRef.current = false;
      setReloading(false);
    }, RELOAD_MS);
  }, []);

  // Round mode aims with the mouse captured, as a game does; Esc lets it go and pauses the round.
  const setAim = useCallback((on: boolean) => {
    const g = game.current;
    if (!g) return;
    g.aiming = on;
    if (!on) g.releaseKeys();
    setAiming(on);
    const hold = !on && g.status === "live";
    g.paused = hold;
    setPaused(hold);
    if (g.status === "live") scene.current?.setRound(hold ? "paused" : "live");
  }, []);

  const captureMouse = useCallback(() => {
    if (lockFailed.current) {
      setAim(true);
      return;
    }
    const fail = () => {
      lockFailed.current = true;
      setAim(true);
    };
    const gotRaw = (on: boolean) => {
      raw.current = on;
      setRawShown(on);
    };
    try {
      const el = document.body as HTMLElement & {
        requestPointerLock(options?: { unadjustedMovement?: boolean }): Promise<void> | void;
      };
      if (!rawWantedRef.current) {
        gotRaw(false);
        const plain = el.requestPointerLock();
        if (plain) plain.catch(fail);
        else window.setTimeout(() => document.pointerLockElement || fail(), 1000);
        return;
      }
      // Raw mouse counts where the browser offers them, else what the system gives. A browser without the promise
      // only says so by not locking.
      const p = el.requestPointerLock({ unadjustedMovement: true });
      if (p)
        p.then(
          () => gotRaw(true),
          () => {
            gotRaw(false);
            return Promise.resolve(el.requestPointerLock()).catch(fail);
          },
        );
      else {
        gotRaw(false);
        window.setTimeout(() => document.pointerLockElement || fail(), 1000);
      }
    } catch {
      fail();
    }
  }, [setAim]);

  const changeRaw = useCallback((on: boolean) => {
    rawWantedRef.current = on;
    setRawWanted(on);
    local.set(RAW_KEY, on ? "1" : "0");
  }, []);

  const changeSensitivity = useCallback((v: number) => {
    const g = game.current;
    if (!g) return;
    g.sensitivity = v;
    setSensitivity(v);
    local.set(SENSITIVITY_KEY, String(v));
  }, []);

  const restartTimer = useRef<number | undefined>(undefined);
  useEffect(() => () => window.clearTimeout(restartTimer.current), []);

  const startRound = useCallback(() => {
    window.clearTimeout(restartTimer.current);
    setNoclip(false);
    const g = game.current;
    if (!g || !scene.current) return;
    void unlock();
    audio.current?.radio();
    setFeed([]);
    setHurt(0);
    setPaused(false);
    window.clearTimeout(reloadTimer.current);
    reloadingRef.current = false;
    setReloading(false);
    setVerdict(null);
    ammoRef.current = MAG;
    setAmmo(MAG);
    if (g.status === "live") scene.current?.setRound("off");
    g.setSolids(scene.current?.roundSolids() ?? []);
    g.start();
    scene.current?.setRound("live", g.mode === "rush");
    captureMouse();
  }, [unlock, captureMouse]);

  useEffect(() => {
    const onLock = () => {
      if (document.pointerLockElement) {
        lockFailed.current = false;
        setAim(true);
      } else if (!lockFailed.current) setAim(false);
    };
    document.addEventListener("pointerlockchange", onLock);
    return () => document.removeEventListener("pointerlockchange", onLock);
  }, [setAim]);

  // The console takes the keyboard: the mouse goes free and the round pauses.
  useEffect(() => {
    if (consoleOpen) releaseMouse();
    if (consoleOpen && lockFailed.current) setAim(false);
  }, [consoleOpen, setAim]);

  // Round mode: the player's movement, 64 ticks a second, drives the eye, the crosshair and the footsteps.
  useEffect(() => {
    const g = game.current;
    if (!g) return;
    let raf = 0;
    let last: number | null = null;
    const loop = (now: number) => {
      raf = requestAnimationFrame(loop);
      const dt = last === null ? 0 : Math.min(0.1, (now - last) / 1000);
      last = now;
      const at = g.frame(dt);
      if (g.status === "live") g.track(scene.current?.roundTarget() ?? null);
      pointerSpeed.current = g.speed;
      // The lobby and results use the wide courtyard camera.
      if (g.status === "live") scene.current?.setView(at.x, at.z, g.yaw, g.pitch, g.duckAmount);
      scene.current?.setSpeed(g.speed);
      audio.current?.steps(g.paused || g.keys.walk || g.keys.duck ? 0 : g.speed);
    };
    raf = requestAnimationFrame(loop);
    const typing = (e: KeyboardEvent) => {
      const t = e.target as HTMLElement | null;
      return consoleOpenRef.current || (t !== null && /^(INPUT|TEXTAREA|SELECT)$/.test(t.tagName));
    };
    // Use C for crouch so moving forward never requires the browser shortcut Ctrl+W.
    const KEYS_BY_CODE: Record<string, keyof RoundGame["keys"]> = {
      KeyW: "w", KeyA: "a", KeyS: "s", KeyD: "d", KeyC: "duck",
    };
    const onDown = (e: KeyboardEvent) => {
      if (typing(e) || flying.current) return;
      const k = KEYS_BY_CODE[e.code];
      if (g.aiming) {
        if (k) g.keys[k] = true;
        g.keys.walk = e.shiftKey;
      }
      // Space and the arrows would scroll the page under the round.
      if (g.aiming && /^(Space|Arrow|Page)/.test(e.code)) e.preventDefault();
      const target = e.target as HTMLElement | null;
      const onButton = target?.closest("button, a, summary") != null;
      if (e.key === "Enter" && !onButton && g.status !== "live") startRound();
      if (e.key === "Enter" && !onButton && g.paused) captureMouse();
      // Without pointer lock the browser doesn't take Esc: pause here.
      if (e.key === "Escape" && lockFailed.current && g.aiming && g.status === "live") setAim(false);
    };
    const onUp = (e: KeyboardEvent) => {
      const k = KEYS_BY_CODE[e.code];
      if (k) g.keys[k] = false;
      if (g.aiming) g.keys.walk = e.shiftKey;
    };
    const release = () => g.releaseKeys();
    let lastMove = 0;
    const onLook = (e: MouseEvent) => {
      if (!g.aiming || g.paused || g.status !== "live") return;
      // Without raw input, pointer lock now and then reports a jump of half the window in one event, out of nowhere.
      // A real flick builds up over a few events, so a big one right after a small one is the jump. Raw counts pass.
      const move = Math.max(Math.abs(e.movementX), Math.abs(e.movementY));
      const jump = !raw.current && move > SPIKE && move > lastMove * 4;
      lastMove = move;
      if (jump) return;
      g.look(e.movementX, e.movementY);
      // Straight to the camera, so the next frame drawn shows it whichever loop runs first.
      const at = g.frame(0);
      scene.current?.setView(at.x, at.z, g.yaw, g.pitch, g.duckAmount);
    };
    const onWheel = (e: WheelEvent) => {
      if (g.aiming) e.preventDefault();
    };
    window.addEventListener("keydown", onDown);
    window.addEventListener("keyup", onUp);
    window.addEventListener("blur", release);
    window.addEventListener("mousemove", onLook);
    window.addEventListener("wheel", onWheel, { passive: false });
    return () => {
      cancelAnimationFrame(raf);
      window.removeEventListener("keydown", onDown);
      window.removeEventListener("keyup", onUp);
      window.removeEventListener("blur", release);
      window.removeEventListener("mousemove", onLook);
      window.removeEventListener("wheel", onWheel);
      audio.current?.steps(0);
    };
  }, [startRound, captureMouse, setAim]);

  const stopSpray = useCallback(() => {
    if (!spray.current) return;
    window.clearInterval(spray.current.timer);
    spray.current = null;
  }, []);

  const canShoot = useCallback(() => {
    return !consoleOpenRef.current && !flying.current;
  }, []);

  const round = useCallback(() => {
    const sp = spray.current;
    if (!sp) return;
    const g = game.current;
    if (!g?.aiming || g.status !== "live" || reloadingRef.current || !canShoot()) {
      stopSpray();
      return;
    }
    if (ammoRef.current <= 0) {
      stopSpray();
      reload();
      return;
    }
    const n = sp.round++;
    ammoRef.current -= 1;
    setAmmo(ammoRef.current);
    const speed = g.speed;
    const accurate = accurateSpeed(speed);
    const k = window.innerHeight / 900;
    const [rx, ry] = RECOIL[Math.min(n, RECOIL.length - 1)];
    const spread = (accurate ? 0 : 14 + (speed / MAX_SPEED) * 90) + (n > 0 ? 4 + n * 0.6 : 0);
    const angle = Math.random() * Math.PI * 2;
    const r = spread * Math.sqrt(Math.random()) * k;
    // Round mode fires through the middle of the screen, where the crosshair is.
    const ax = window.innerWidth / 2;
    const ay = window.innerHeight / 2;
    const x = ax + rx * k + Math.cos(angle) * r;
    const y = ay + ry * k + Math.sin(angle) * r;
    audio.current?.gunshot();
    const result = scene.current?.shoot((x / window.innerWidth) * 2 - 1, 1 - (y / window.innerHeight) * 2) ?? null;
    if (result?.screen === "question") {
      audio.current?.click();
      pushFeed(ANSWER_FEED);
    } else if (result?.kind === "enemy") audio.current?.shatter(result.head === true);
    else if (result && result.kind !== "baguette" && result.kind !== "cover") audio.current?.shatter(result.kind === "break");
    if (result?.kind === "enemy")
      pushFeed({ who: "YOU", team: "ct", what: result.head ? "CUTOUT · HEADSHOT" : "CUTOUT", color: "#f2f2f2", own: true });
    if (n === 0) {
      const before = g.score;
      const chain = g.streak;
      const hit = result?.kind === "enemy";
      g.firstShot(hit, result?.head === true);
      if (hit && accurate) audio.current?.combo(g.streak);
      const text = !accurate ? `MOVING · ${Math.round(speed)} u/s`
        : !hit ? "MISS"
        : g.mode === "rush" ? `+${g.score - before} · ${g.streak} IN A ROW`
        : "ACCURATE";
      setVerdict({ id: ++ids.current, text: chain && !g.streak ? text + " · RESET" : text, ok: accurate && hit });
    } else {
      g.recordFollowUp(result?.kind === "enemy");
      if (result?.kind === "enemy") g.sprayKill(result.head === true);
    }
    if (result?.screen === "sheet") pushFeed(SHEET_FEED);
    if (result?.kind === "baguette" && performance.now() - baguetteAt.current > 1500) {
      baguetteAt.current = performance.now();
      pushFeed(BAGUETTE_FEED);
    }
  }, [canShoot, reload, stopSpray, pushFeed]);

  const startSpray = useCallback(() => {
    stopSpray();
    spray.current = { timer: window.setInterval(round, ROUND_MS), round: 0 };
    round();
  }, [round, stopSpray]);

  // Round mode: the mouse button fires while aiming, wherever the captured pointer is.
  useEffect(() => {
    const onDown = (e: MouseEvent) => {
      const g = game.current;
      if (!g || e.button !== 0 || !g.aiming || g.paused || g.status !== "live" || reloadingRef.current) return;
      if (lockFailed.current && (e.target as HTMLElement | null)?.closest("a, button, input, [data-no-shoot]")) return;
      startSpray();
    };
    window.addEventListener("mousedown", onDown);
    return () => window.removeEventListener("mousedown", onDown);
  }, [startSpray]);

  useEffect(() => {
    if (!verdict) return;
    const timer = window.setTimeout(() => setVerdict(null), 1400);
    return () => window.clearTimeout(timer);
  }, [verdict]);

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key.toLowerCase() === "r" && canShoot() && !e.ctrlKey && !e.metaKey) reload();
    };
    window.addEventListener("pointerup", stopSpray);
    window.addEventListener("pointercancel", stopSpray);
    window.addEventListener("blur", stopSpray);
    window.addEventListener("keydown", onKey);
    return () => {
      stopSpray();
      window.removeEventListener("pointerup", stopSpray);
      window.removeEventListener("pointercancel", stopSpray);
      window.removeEventListener("blur", stopSpray);
      window.removeEventListener("keydown", onKey);
    };
  }, [canShoot, reload, stopSpray]);

  const toggleSoundRef = useRef(() => {});
  const toggleSound = () => {
    const a = audio.current;
    if (!a) return;
    if (!a.unlocked) {
      void unlock();
      return;
    }
    a.setMuted(!a.muted);
    setSound(a.muted ? "off" : "on");
  };
  toggleSoundRef.current = toggleSound;

  // The slider and the volume command: above 0 sets the volume and unmutes, 0 mutes.
  const changeVolume = useCallback(
    (v: number) => {
      const a = audio.current;
      if (!a) return;
      if (v > 0) {
        volumeRef.current = v;
        setVolume(v);
        local.set(VOLUME_KEY, String(v));
        a.volume = v;
        void unlock();
      }
      a.setMuted(v === 0);
      setSound(v === 0 ? "off" : "on");
    },
    [unlock],
  );

  const runCommand = useCallback(
    (cmd: string): string[] => {
      const [name, ...args] = cmd.trim().split(/\s+/);
      const arg = args.join(" ");
      switch (name.toLowerCase()) {
        case "":
          return [];
        case "help":
        case "find":
        case "cmdlist":
          return commandHelp(arg);
        case "demo_gototick": {
          const n = Number(arg);
          const t = n - SHOT_TICK;
          if (!Number.isInteger(n)) return ["Usage: demo_gototick <tick>"];
          if (t < FIRST || t > FIRST + 102) return [`Tick ${n} is outside this clip (195213-195315).`];
          const speed = speedAt(t);
          const keys = KEYS.filter(([, bit]) => (BUTTONS[t - FIRST] & bit) !== 0).map(([key]) => key).join("") || "-";
          return [
            `Tick ${n}: ${speed.toFixed(1)} u/s, keys ${keys}, ${accurateSpeed(speed) ? "ACCURATE" : "MOVING"} (limit ${Math.round(LIMIT)} u/s)`,
          ];
        }
        case "sv_cheats":
          if (!arg) return [`sv_cheats ${Number(chaos)}`];
          if (arg !== "1" && arg !== "0") return ["Usage: sv_cheats <0|1>"];
          if (arg === "1") {
            setChaos(true);
            audio.current?.flashbang();
            return ["sv_cheats changed to 1. Accuracy is still measured honestly."];
          }
          setChaos(false);
          return ["sv_cheats changed to 0."];
        case "rush_b":
        case "rush":
          setChaos((c) => !c);
          audio.current?.slam();
          return ["Rush B. Everyone B."];
        case "noclip": {
          if (arg && arg !== "0" && arg !== "1") return ["Usage: noclip [0|1]"];
          const on = arg ? arg === "1" : !noclip;
          if (on && !scene.current) return ["Wait for the 3D scene."];
          setNoclip(on);
          if (on) setConsoleOpen(false);
          return [on ? "noclip ON" : "noclip OFF"];
        }
        case "volume": {
          const engine = audio.current;
          if (!engine) return ["Audio is loading."];
          if (!arg) return [`volume ${engine.muted ? 0 : engine.volume}`];
          const v = Number(arg);
          if (!(v >= 0 && v <= 1)) return ["Usage: volume <0-1>"];
          changeVolume(v);
          return [`volume ${v}`];
        }
        case "cope":
          return [`Checker Of Players' Excuses. Excuse: "he was running." KSCERATO: ${timingText(SHOT)}. Denied.`];
        case "posture_check":
        case "posture":
          postureCheck();
          return ["Posture check. Sit up straight."];
        case "data":
          scene.current?.dataIsSexy();
          return ["Data is sexy."];
        case "baguette":
          return ["0 u/s. Always accurate. Shoot it."];
        case "paris":
        case "eiffel":
          scene.current?.sparkle();
          return ["Bonsoir, Paris."];
        case "gg":
          return ["Long live critical thinking."];
        case "god":
          return ["Godmode doesn't fix counter-strafing."];
        case "give":
          return [`Unknown item '${arg}'. You already have everything: it's free.`];
        case "snd_mute":
          audio.current?.setMuted(true);
          setSound("off");
          return ["Sound off."];
        case "snd_unmute":
          void unlock();
          audio.current?.setMuted(false);
          setSound("on");
          return ["Sound on."];
        case "play":
        case "round":
          location.href = PLAY;
          return ["Opening games."];
        case "sensitivity":
        case "sens": {
          const g = game.current;
          const v = Number(arg);
          if (!g) return ["Only in a round: play"];
          if (!arg) return [`sensitivity ${g.sensitivity}`];
          if (!(v >= MIN_SENSITIVITY && v <= MAX_SENSITIVITY))
            return [`Usage: sensitivity <${MIN_SENSITIVITY}-${MAX_SENSITIVITY}>`];
          changeSensitivity(v);
          return [`sensitivity ${v}`];
        }
        case "mp_restartgame": {
          const delay = Number(arg);
          if (!arg || !Number.isInteger(delay) || delay < 0 || delay > 60)
            return ["Usage: mp_restartgame <0-60>"];
          window.clearTimeout(restartTimer.current);
          if (!delay) return ["Restart cancelled."];
          setConsoleOpen(false);
          setNoclip(false);
          restartTimer.current = window.setTimeout(() => {
            setConsoleOpen(false);
            startRound();
          }, delay * 1000);
          return [`Restart in ${delay}s.`];
        }
        case "kill":
          setNoclip(false);
          setConsoleOpen(false);
          startRound();
          return ["New round."];
        case "quit":
        case "disconnect":
          location.href = PLAY;
          setNoclip(false);
          setConsoleOpen(false);
          return ["Disconnected."];
        case "connect":
          return ["This is a website."];
        case "echo":
          return [arg];
        case "bot_kick":
          return ["Kicked 9 bots. The panel stays."];
        case "clear":
          return ["\u0000clear"];
        default:
          return [`Unknown command: ${name}`];
      }
    },
    [noclip, chaos, unlock, postureCheck, startRound, changeSensitivity, changeVolume],
  );

  const ammoCount = (
    <span className={`ammo${ammo <= 5 ? " low" : ""}`}>
      {reloading ? "Reloading" : <><b>{ammo}</b> / {MAG}</>}
    </span>
  );
  const feedList = (
    <ol className="hud-feed" aria-hidden="true">
      {feed.map((f) => (
        <li key={f.id} className={f.own ? "own" : ""}>
          <b className={f.team}>{f.who}</b>
          <Rifle />
          <em ref={(el) => el?.style.setProperty("color", f.color)}>{f.what}</em>
        </li>
      ))}
    </ol>
  );

  return (
    <div className={`insane-root stage-reveal${chaos ? " chaos" : ""}`}>
      <canvas ref={canvasRef} className="insane-canvas" aria-hidden="true" />
      {(!webgl || lost) && <div className="insane-fallback" aria-hidden="true" />}
      <div className="insane-grain" aria-hidden="true" />
      <div className="insane-scan" aria-hidden="true" />

      {boom && <div className="insane-boom" aria-hidden="true" />}

      <div className={`insane-hero${noclip ? " in-flight" : ""}`}>
        {game.current && (
          <RoundHud
            game={game.current}
            waiting={!webgl ? "WebGL unavailable" : !roundLoaded ? "Loading courtyard…" : null}
            version={roundVersion}
            feed={feedList}
            hurt={hurt}
            paused={paused && !consoleOpen && !noclip}
            verdict={verdict}
            onStart={startRound}
            onResume={captureMouse}
            onSensitivity={changeSensitivity}
            raw={rawShown}
            rawWanted={rawWanted}
            onRaw={changeRaw}
            ammo={
              <p className="hint hint-shoot" data-no-shoot>
                <span className="cs-key">R</span>Reload
                {ammoCount}
              </p>
            }
          />
        )}
      </div>

      <div className="corner corner-left" data-no-shoot>
        <button className="hint" onClick={() => setConsoleOpen(true)}>
          <span className="cs-key">`</span>Console
        </button>
        <button className="hint" onClick={toggleSound}>
          <span className="cs-key">M</span>
          {sound === "waiting" ? "Enable sound" : sound === "on" ? "Sound on" : "Sound off"}
        </button>
        <input
          className="volume"
          type="range"
          min={0}
          max={1}
          step={0.01}
          value={sound === "off" ? 0 : volume}
          onChange={(e) => changeVolume(Number(e.target.value))}
          aria-label="Volume"
          aria-valuetext={`${Math.round((sound === "off" ? 0 : volume) * 100)}%`}
          ref={(el) => el?.style.setProperty("--fill", `${(sound === "off" ? 0 : volume) * 100}%`)}
        />
      </div>

      {posture && (
        <div className="radio-line" data-no-shoot role="status">
          <p>
            <b>COPE</b> (RADIO): Posture check.
          </p>
          <button className="hint" onClick={() => setPosture(false)}>
            Dismiss
          </button>
        </div>
      )}

      {chaos && <p className="chaos-banner" aria-hidden="true">RUSH B · RUSH B · RUSH B · RUSH B · RUSH B · RUSH B ·</p>}

      {noclip && (
        <div className="flight" data-no-shoot onPointerMove={(e) => {
          if (consoleOpen || !(e.buttons & 1)) return;
          flight.current.dx += e.movementX;
          flight.current.dy += e.movementY;
        }}>
          <div className="flight-hint hint">
            <b>NOCLIP</b> WASD move · Drag or arrows to look · Space up · Q down · Shift boost
            <button className="cs-key" onClick={() => setNoclip(false)}>Esc · Exit</button>
          </div>
        </div>
      )}
      <Crosshair speedRef={pointerSpeed} centered={aiming && !paused} />
      <Console open={consoleOpen} onCommand={runCommand} onClose={() => setConsoleOpen(false)} onKey={() => audio.current?.key()} />
    </div>
  );
}

// A rifle, side on, for the kill feed.
function Rifle() {
  return (
    <svg className="gun" viewBox="0 0 64 20" aria-hidden="true">
      <path
        d="M2 8h30l2-3h10l1 3h17v3H47l-1 2h-5l-2 6h-6l2-6h-4l-3 3h-5l1-3H9l-3 4H1l2-5z"
        fill="currentColor"
      />
    </svg>
  );
}
