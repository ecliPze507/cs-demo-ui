// The panel's logic without Panorama: runs in CS2's V8 and in Node (test_panel.js).
// Data: CsDemoUiData (index) and CsDemoUiChunks ("player_chunk" -> base64), written by build.py.
var CsDemoUiCore = (function () {
    var TICK_BYTES = 6;
    var WORD_NONE = 7;
    var KEYS = [['W', 1], ['A', 2], ['S', 4], ['D', 8], ['WALK', 16], ['DUCK', 32]];
    var B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
    var b64Value = null;

    // Panorama's V8 has no atob.
    function decodeBase64(text) {
        if (!b64Value) {
            b64Value = new Uint8Array(128);
            for (var i = 0; i < 64; i++) b64Value[B64.charCodeAt(i)] = i;
        }
        var pad = text.endsWith('==') ? 2 : text.endsWith('=') ? 1 : 0;
        var out = new Uint8Array(text.length / 4 * 3 - pad);
        for (var at = 0, o = 0; at < text.length; at += 4) {
            var n = b64Value[text.charCodeAt(at)] << 18 | b64Value[text.charCodeAt(at + 1)] << 12 |
                b64Value[text.charCodeAt(at + 2)] << 6 | b64Value[text.charCodeAt(at + 3)];
            out[o++] = n >> 16;
            if (o < out.length) out[o++] = n >> 8 & 255;
            if (o < out.length) out[o++] = n & 255;
        }
        return out;
    }

    function History(index, chunks) {
        this.index = index;
        this.chunks = chunks;
        this.views = {};
        this.decoded = 0;
    }

    History.prototype.view = function (player, chunk) {
        var key = player + '_' + chunk;
        var view = this.views[key];
        if (view === undefined) {
            var text = this.chunks[key];
            view = null;
            if (text) {
                var bytes = decodeBase64(text);
                view = new DataView(bytes.buffer);
                this.decoded++;
            }
            this.views[key] = view;
        }
        return view;
    };

    // The newest entry of a [[tick offset, value], ...] list at or before the offset.
    function valueAt(changes, offset) {
        var low = 0, high = changes.length - 1, found = -1;
        while (low <= high) {
            var middle = low + high >> 1;
            if (changes[middle][0] <= offset) { found = middle; low = middle + 1; } else { high = middle - 1; }
        }
        return found < 0 ? 0 : changes[found][1];
    }

    // One player's tick, or null outside the file or without a live pawn.
    History.prototype.at = function (player, tick) {
        var index = this.index;
        var offset = tick - index.firstTick;
        if (player < 0 || player >= index.players.length || offset < 0 || offset >= index.tickCount) return null;
        var view = this.view(player, Math.floor(offset / index.chunkTicks));
        if (!view) return null;
        var at = offset % index.chunkTicks * TICK_BYTES;
        var state = view.getUint8(at + 4);
        if ((state & 7) === WORD_NONE) return null;
        var keys = view.getUint8(at + 5);
        var weapon = index.weapons[valueAt(index.players[player].weapons, offset)];
        var second = (state & 8) !== 0;
        return {
            tick: tick,
            speed: view.getFloat32(at, true),
            word: index.words[state & 7],
            wordCode: state & 7,
            scoped: (state & 16) !== 0,
            keys: keys & 128 ? keys & 127 : -1,
            weapon: weapon ? weapon[0] : '',
            // 0.34 of max speed, shown to the unit; the word itself was decided from float32 values by encode.py.
            limit: weapon && weapon[3] ? 0.34 * (second ? weapon[2] : weapon[1]) : -1,
            maxSpeed: weapon ? (second ? weapon[2] : weapon[1]) : 250,
        };
    };

    // The file's player for the pawn on screen: by Steam ID when the game gives one (not for bots), then by the
    // game's own pawn -> controller list, else by the pawn index the file had on that tick.
    History.prototype.playerOf = function (pawnIndex, tick, demoPlayers, xuid) {
        var players = this.index.players, i;
        if (xuid && xuid !== '0') {
            for (i = 0; i < players.length; i++) {
                if (players[i].steamId === xuid) return i;
            }
        }
        if (demoPlayers) {
            for (i = 0; i < demoPlayers.length; i++) {
                if (demoPlayers[i].nPawnEntIndex !== pawnIndex) continue;
                for (var p = 0; p < players.length; p++) {
                    if (players[p].controller === demoPlayers[i].nEntIndex) return p;
                }
            }
        }
        var offset = tick - this.index.firstTick;
        for (i = 0; i < players.length; i++) {
            if (valueAt(players[i].pawns, offset) === pawnIndex) return i;
        }
        return -1;
    };

    function shotsBetween(shots, first, last) {
        var low = 0, high = shots.length;
        while (low < high) {
            var middle = low + high >> 1;
            if (shots[middle] < first) low = middle + 1; else high = middle;
        }
        var out = [];
        for (; low < shots.length && shots[low] <= last; low++) out.push(shots[low]);
        return out;
    }

    // Everything the graph draws for the `ticks` ticks ending at `tick`, in a width x height box, y down.
    // -> { curve: [[x,y]...] runs, limit: y or -1, shots: [[x,y]...], lanes: [{key, runs: [[x0,x1]...]}], top }
    History.prototype.graph = function (player, tick, ticks, width, height) {
        var laneHeight = 4, lanesHeight = KEYS.length * laneHeight;
        var plot = height - lanesHeight;
        var now = this.at(player, tick);
        var top = now ? Math.max(now.maxSpeed, 250) : 250;
        var first = tick - ticks + 1;
        var step = width / (ticks - 1);
        var curve = [], run = null, lanes = [], open = [], rows = {};
        for (var k = 0; k < KEYS.length; k++) { lanes.push({ key: KEYS[k][0], runs: [] }); open.push(-1); }
        for (var t = first; t <= tick; t++) {
            var r = this.at(player, t);
            var x = (t - first) * step;
            if (r) {
                rows[t] = r;
                if (!run) { run = []; curve.push(run); }
                run.push([x, plot - Math.min(r.speed, top) / top * plot]);
            } else {
                run = null;
            }
            for (k = 0; k < KEYS.length; k++) {
                var down = !!r && r.keys >= 0 && (r.keys & KEYS[k][1]) !== 0;
                if (down && open[k] < 0) open[k] = x;
                if (open[k] >= 0 && (!down || t === tick)) {
                    lanes[k].runs.push([open[k], down ? x + step : x]);
                    open[k] = -1;
                }
            }
        }
        var shots = shotsBetween(this.index.players[player] ? this.index.players[player].shots : [], first, tick)
            .filter(function (t) { return rows[t]; })
            .map(function (t) { return [(t - first) * step, plot - Math.min(rows[t].speed, top) / top * plot]; });
        return {
            curve: curve,
            limit: now && now.limit >= 0 ? plot - now.limit / top * plot : -1,
            shots: shots,
            lanes: lanes,
            laneTop: plot,
            laneHeight: laneHeight,
            top: top,
        };
    };

    // Slow motion (measurement-spec item 15): Panorama gives whole ticks, so the share of the tick is the frame
    // time since the tick changed, at the playback speed.
    function Glide() {
        this.tick = -1;
        this.changedAt = 0;
    }

    Glide.prototype.fraction = function (tick, nowMs, timeScale, secondsPerTick, paused) {
        if (tick !== this.tick) {
            this.contiguous = tick === this.tick + 1;
            this.tick = tick;
            this.changedAt = nowMs;
        }
        if (paused || !(timeScale > 0) || timeScale >= 0.5 || !this.contiguous) return 1;
        var f = (nowMs - this.changedAt) / 1000 * timeScale / secondsPerTick;
        return f < 0 ? 0 : f > 1 ? 1 : f;
    };

    function drawnSpeed(previous, current, fraction) {
        return previous + (current - previous) * fraction;
    }

    function distanceText(row) {
        if (row.limit < 0 || row.wordCode < 1 || row.wordCode > 3) return '';
        if (row.wordCode === 2) return 'may be inaccurate';
        var n = Math.floor(Math.abs(row.speed - row.limit));
        var side = row.wordCode === 1 ? 'under' : 'over';
        return (n < 1 ? 'just ' : n + ' ') + side + ' limit';
    }

    return {
        History: History, Glide: Glide, decodeBase64: decodeBase64, drawnSpeed: drawnSpeed,
        distanceText: distanceText, KEYS: KEYS,
    };
})();

if (typeof module !== 'undefined') module.exports = CsDemoUiCore;
