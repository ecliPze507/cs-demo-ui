// The Panorama side. build.py appends this (after the data and core.js) to the game's own huddemocontroller
// script, so $.GetContextPanel() is CSGOHudDemoController and Valve's demo bar runs unchanged above it.
// No layout or stylesheet: a compiled layout can't be written without Valve's compiler, so every panel is made
// here and styled inline.
(function () {
    var GRAPH_TICKS = 128, GRAPH_WIDTH = 384, GRAPH_HEIGHT = 96;
    var COLORS = ['#8a8a8a', '#7bd88f', '#e8d44d', '#f0a030', '#e05a4a', '#d0d0d0'];
    var LIMIT_COLOR = '#ffffff70', CURVE_COLOR = '#ffffffee', SHOT_COLOR = '#ffffff', LANE_COLOR = '#ffffff90';

    var cp = $.GetContextPanel();
    var history = new CsDemoUiCore.History(CsDemoUiData, CsDemoUiChunks);
    var glide = new CsDemoUiCore.Glide();
    var root = null, canvas = null, bars = null, labels = {};
    var drawnTick = -1, drawnPlayer = -1, previousRow = null, currentRow = null;
    var frames = 0, graphDraws = 0, graphMs = 0, lastMsgTick = -1, probe = '';

    function make(type, parent, id, style) {
        var el = $.CreatePanel(type, parent, id);
        el.hittest = false;
        for (var name in style) el.style[name] = style[name];
        return el;
    }

    function text(id, parent, size, color) {
        labels[id] = make('Label', parent, id, { fontSize: size + 'px', color: color, fontFamily: 'Stratum2' });
        labels[id].shown = null;
    }

    function label(id, value) {
        if (labels[id].shown !== value) {
            labels[id].text = value;
            labels[id].shown = value;
        }
    }

    function build() {
        var hud = cp.GetParent() || cp;
        var old = hud.FindChild('CsDemoUi');
        if (old) old.DeleteAsync(0);
        root = make('Panel', hud, 'CsDemoUi', {
            flowChildren: 'down', horizontalAlign: 'left', verticalAlign: 'bottom',
            marginLeft: '24px', marginBottom: '150px', width: GRAPH_WIDTH + 'px',
        });
        text('CsDemoUiWeapon', root, 16, '#d0d0d0');
        var row = make('Panel', root, '', { flowChildren: 'right' });
        text('CsDemoUiSpeed', row, 44, '#ffffff');
        var side = make('Panel', row, '', { flowChildren: 'down', marginLeft: '12px', marginTop: '6px' });
        text('CsDemoUiWord', side, 18, COLORS[0]);
        text('CsDemoUiLine', side, 14, '#b0b0b0');
        var graph = make('Panel', root, 'CsDemoUiGraph', {
            width: GRAPH_WIDTH + 'px', height: GRAPH_HEIGHT + 'px', marginTop: '4px',
            borderTop: '1px solid #ffffff30', borderBottom: '1px solid #ffffff30',
        });
        try {
            canvas = make('UICanvas', graph, 'CsDemoUiCanvas', { width: '100%', height: '100%' });
        } catch (e) {
            canvas = null;
        }
        if (!canvas || !canvas.DrawSoftLinePointsJS) {
            canvas = null;
            var host = make('Panel', graph, 'CsDemoUiBars', { width: '100%', height: '100%', flowChildren: 'right' });
            bars = [];
            for (var i = 0; i < GRAPH_TICKS; i++) {
                bars.push(make('Panel', host, '', {
                    width: GRAPH_WIDTH / GRAPH_TICKS + 'px', height: '0px', verticalAlign: 'bottom',
                    backgroundColor: CURVE_COLOR,
                }));
            }
        }
        text('CsDemoUiDebug', root, 12, '#909090');
    }

    function line(points, width, color) {
        var flat = [];
        for (var i = 0; i < points.length; i++) flat.push(points[i][0], points[i][1]);
        canvas.DrawSoftLinePointsJS(points.length, flat, width, 1.0, color);
    }

    function drawCanvas(g, width) {
        var i, k;
        canvas.ClearJS('rgba(0,0,0,0)');
        if (g.limit >= 0) {
            for (var x = 0; x < width; x += 8) line([[x, g.limit], [Math.min(x + 4, width), g.limit]], 1, LIMIT_COLOR);
        }
        for (k = 0; k < g.lanes.length; k++) {
            var y = g.laneTop + k * g.laneHeight + g.laneHeight / 2;
            for (i = 0; i < g.lanes[k].runs.length; i++) {
                line([[g.lanes[k].runs[i][0], y], [g.lanes[k].runs[i][1], y]], 2, LANE_COLOR);
            }
        }
        for (i = 0; i < g.curve.length; i++) {
            if (g.curve[i].length > 1) line(g.curve[i], 2, CURVE_COLOR);
        }
        for (i = 0; i < g.shots.length; i++) {
            line([[g.shots[i][0], g.shots[i][1] - 6], [g.shots[i][0], g.shots[i][1] + 6]], 2, SHOT_COLOR);
        }
    }

    // Without a canvas: one thin panel per tick, its height set when the tick changes. Speed only.
    function drawBars(player, tick) {
        for (var b = 0; b < GRAPH_TICKS; b++) {
            var row = history.at(player, tick - GRAPH_TICKS + 1 + b);
            var top = row ? Math.max(row.maxSpeed, 250) : 250;
            var height = row ? Math.max(1, Math.round(Math.min(row.speed, top) / top * GRAPH_HEIGHT)) : 0;
            if (bars[b].shown !== height) {
                bars[b].style.height = height + 'px';
                bars[b].shown = height;
            }
        }
    }

    function drawGraph(player, tick) {
        var started = Date.now();
        if (canvas) {
            var width = GRAPH_WIDTH, height = GRAPH_HEIGHT;
            if (canvas.IsSizeValid && canvas.IsSizeValid() && canvas.actualuiscale_x > 0) {
                width = canvas.actuallayoutwidth / canvas.actualuiscale_x;
                height = canvas.actuallayoutheight / canvas.actualuiscale_y;
            }
            drawCanvas(history.graph(player, tick, GRAPH_TICKS, width, height), width);
        } else {
            drawBars(player, tick);
        }
        graphDraws++;
        graphMs += Date.now() - started;
    }

    function xuid() {
        try {
            return String(GameStateAPI.GetHudPlayerXuid() || '');
        } catch (e) {
            return '';
        }
    }

    function show(state) {
        var tick = state.nTick + (CsDemoUiData.tickOffset || 0);
        var players = cp.GetDemoPlayers ? cp.GetDemoPlayers() : null;
        var id = xuid();
        var player = history.playerOf(state.nSpectatingPlayerId, tick, players, id);
        if (player !== drawnPlayer) { previousRow = null; drawnTick = -1; }
        if (tick !== drawnTick) {
            var row = player >= 0 ? history.at(player, tick) : null;
            previousRow = tick === drawnTick + 1 ? currentRow : row;
            currentRow = row;
        }
        var fraction = glide.fraction(tick, Date.now(), state.fTimeScale, state.nSecondsPerTick, state.bIsPaused);

        if (currentRow) {
            var speed = CsDemoUiCore.drawnSpeed(previousRow ? previousRow.speed : currentRow.speed, currentRow.speed,
                fraction);
            label('CsDemoUiWeapon', currentRow.weapon + (currentRow.scoped ? '  scoped' : ''));
            label('CsDemoUiSpeed', String(Math.round(speed)));
            label('CsDemoUiWord', currentRow.word);
            label('CsDemoUiLine', (currentRow.limit >= 0 ? 'limit ' + Math.round(currentRow.limit) + '   ' : '') +
                CsDemoUiCore.distanceText(currentRow));
            if (labels.CsDemoUiWord.code !== currentRow.wordCode) {
                labels.CsDemoUiWord.style.color = COLORS[currentRow.wordCode] || COLORS[0];
                labels.CsDemoUiWord.code = currentRow.wordCode;
            }
        } else {
            label('CsDemoUiWeapon', player < 0 ? 'no player in the file for pawn ' + state.nSpectatingPlayerId : '');
            label('CsDemoUiSpeed', '');
            label('CsDemoUiWord', 'NO DATA');
            label('CsDemoUiLine', '');
        }
        if (player >= 0 && (tick !== drawnTick || player !== drawnPlayer)) drawGraph(player, tick);
        drawnTick = tick;
        drawnPlayer = player;

        // The test readout: what Panorama gave this frame, for screenshots and the console log.
        frames++;
        label('CsDemoUiDebug', 'nTick ' + state.nTick + '  pawn ' + state.nSpectatingPlayerId + '  xuid ' + id +
            '  file player ' + player + '  x' + Number(state.fTimeScale).toFixed(2) +
            (state.bIsPaused ? '  paused' : '') + '  glide ' + fraction.toFixed(2) + '  graph ' +
            (graphDraws ? (graphMs / graphDraws).toFixed(2) : '-') + ' ms x' + graphDraws + '\n' + probe);
        if (state.nTick !== lastMsgTick) {
            lastMsgTick = state.nTick;
            $.Msg('csdemoui,' + frames + ',' + state.nTick + ',' + Date.now() + ',' + state.fTimeScale + ',' +
                (state.bIsPaused ? 1 : 0) + ',' + state.nSpectatingPlayerId + ',' + id + ',' + player + ',' +
                (currentRow ? currentRow.speed.toFixed(3) : '') + '\n');
        }
    }

    function frame() {
        var state = cp.GetDemoControllerState ? cp.GetDemoControllerState() : null;
        if (!state) {
            $.Schedule(1, frame);
            return;
        }
        try {
            show(state);
        } catch (e) {
            $.Msg('csdemoui error: ' + e + '\n');
            $.Schedule(1, frame);
            return;
        }
        $.Schedule(0, frame);
    }

    // What this build of the game allows, shown in the readout: the in-game test's yes/no answers.
    function probeGame() {
        var found = ['canvas ' + (canvas ? 'yes' : 'no')];
        function ask(name, fn) {
            try { found.push(name + ' ' + fn()); } catch (e) { found.push(name + ' ?'); }
        }
        ask('insecure', function () { return GameInterfaceAPI.HasCommandLineParm('-insecure') ? 'yes' : 'no'; });
        ask('cl_demo_predict', function () { return GameInterfaceAPI.GetSettingString('cl_demo_predict'); });
        ask('data', function () {
            var size = 0;
            for (var key in CsDemoUiChunks) size += CsDemoUiChunks[key].length;
            return (size / 1048576).toFixed(1) + ' MB';
        });
        probe = found.join(', ');
        $.Msg('csdemoui probe: ' + probe + '\n');
    }

    try {
        build();
        probeGame();
        $.Msg('csdemoui: ' + CsDemoUiData.players.length + ' players, ticks ' + CsDemoUiData.firstTick + ' to ' +
            (CsDemoUiData.firstTick + CsDemoUiData.tickCount - 1) + '\n');
        $.Schedule(0, frame);
    } catch (e) {
        $.Msg('csdemoui failed to start: ' + e + '\n');
    }
})();
