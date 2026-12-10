// A stand-in for the few Panorama calls the panel uses, to run it in Node. It proves the script's own logic,
// not that CS2 behaves like this.
//   node fake_panorama.js <script.js> <steps.json> [graph.svg]
// steps.json: {canvas: bool, steps: [{state, players, xuid, ms, expect: {label id: text}}]}
// Prints one JSON line: {failures: [...], frames, draws, msgs}.
'use strict';
const fs = require('fs');
const vm = require('vm');

const [scriptPath, stepsPath, svgPath] = process.argv.slice(2);
const plan = JSON.parse(fs.readFileSync(stepsPath, 'utf8'));

let now = 1000000;
const scheduled = [];
const msgs = [];
const lines = [];
let clears = 0;

function panel(type, parent, id) {
    const p = {
        type, id, children: [], style: {}, text: '', hittest: true, deleted: false,
        GetParent: () => parent,
        FindChild: (name) => p.children.find((c) => c.id === name && !c.deleted) || null,
        FindChildTraverse(name) {
            for (const c of p.children) {
                if (c.deleted) continue;
                if (c.id === name) return c;
                const found = c.FindChildTraverse(name);
                if (found) return found;
            }
            return null;
        },
        DeleteAsync() { p.deleted = true; },
    };
    if (type === 'UICanvas') {
        if (!plan.canvas) throw new Error('no such panel type');
        p.IsSizeValid = () => true;
        p.actualuiscale_x = p.actualuiscale_y = 1.5;
        p.actuallayoutwidth = 384 * 1.5;
        p.actuallayoutheight = 96 * 1.5;
        p.ClearJS = () => { clears++; lines.length = 0; };
        p.DrawSoftLinePointsJS = (count, flat, width, soft, color) => {
            if (flat.length !== count * 2 || flat.some((v) => !Number.isFinite(v))) throw new Error('bad points');
            lines.push({ flat: flat.slice(), width, color });
        };
    }
    if (parent) parent.children.push(p);
    return p;
}

const hud = panel('CSGOHud', null, 'Hud');
const cp = panel('CSGOHudDemoController', hud, 'HudDemoController');
let step = null;
cp.GetDemoControllerState = () => (step ? step.state : null);
cp.GetDemoPlayers = () => (step ? step.players || [] : []);

const context = {
    $: {
        GetContextPanel: () => cp,
        CreatePanel: (type, parent, id) => panel(type, parent, id),
        Schedule: (delay, fn) => scheduled.push(fn),
        Msg: (text) => msgs.push(text),
    },
    GameStateAPI: { GetHudPlayerXuid: () => (step ? step.xuid || '0' : '0') },
    GameInterfaceAPI: { HasCommandLineParm: () => true, GetSettingString: () => '2' },
    Date: { now: () => now },
    Math, Number, String, Uint8Array, DataView,
};
vm.createContext(context);
vm.runInContext(fs.readFileSync(scriptPath, 'utf8'), context, { filename: scriptPath });

function runFrame() {
    const fns = scheduled.splice(0);
    for (const fn of fns) fn();
    return fns.length;
}

const failures = [];
let frames = 0;
for (const s of plan.steps) {
    step = s;
    now += s.ms === undefined ? 4 : s.ms;
    if (!runFrame()) failures.push('no frame scheduled before tick ' + s.state.nTick);
    frames++;
    for (const id in s.expect || {}) {
        const el = hud.FindChildTraverse(id);
        const got = el ? el.text : '(no panel)';
        if (got !== s.expect[id]) failures.push(`tick ${s.state.nTick} ${id}: "${got}", expected "${s.expect[id]}"`);
    }
}
for (const m of msgs) if (m.includes('error') || m.includes('failed')) failures.push(m.trim());

if (svgPath) {
    const bars = hud.FindChildTraverse('CsDemoUiBars');
    let body = lines.map((l) => {
        const pts = [];
        for (let i = 0; i < l.flat.length; i += 2) pts.push(l.flat[i].toFixed(1) + ',' + l.flat[i + 1].toFixed(1));
        const rgb = l.color.slice(0, 7), alpha = parseInt(l.color.slice(7) || 'ff', 16) / 255;
        return `<polyline points="${pts.join(' ')}" fill="none" stroke="${rgb}" stroke-opacity="${alpha.toFixed(2)}" stroke-width="${l.width}"/>`;
    }).join('\n');
    if (bars) {
        body = bars.children.map((b, i) => {
            const h = parseFloat(b.style.height);
            return `<rect x="${i * 3}" y="${96 - h}" width="3" height="${h}" fill="#fff"/>`;
        }).join('\n');
    }
    fs.writeFileSync(svgPath, `<svg xmlns="http://www.w3.org/2000/svg" width="768" height="192" viewBox="0 0 384 96">` +
        `<rect width="384" height="96" fill="#1b1f24"/>\n${body}\n</svg>\n`);
}

const debug = hud.FindChildTraverse('CsDemoUiDebug');
console.log(JSON.stringify({
    failures, frames, clears, lines: lines.length, msgs: msgs.length, debug: debug ? debug.text : '',
    bars: (hud.FindChildTraverse('CsDemoUiBars') || { children: [] }).children.length,
}));
