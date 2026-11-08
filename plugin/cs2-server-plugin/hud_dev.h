#pragma once

// Switches for test runs, from the game process's environment, which the test bench sets (tools/testbench.ps1). Each is
// read once.

// HUD_DEV_FORCE_DELTA=1: the networked velocity is hidden from the speed tracker (the CSV still logs it), so the
// position fallback older demos need can be scored against it (test T2).
bool HudIsDeltaForced();
// HUD_DEV_HIDE_FIELD="m_flVelocityModifier,CCSPlayerPawn::m_bIsScoped": the schema lookup (schema.cpp) misses these
// fields, as after a CS2 update that renamed them (the list's form: HudIsFieldHiddenIn, hud_fields.h). Each is logged
// the first time.
bool HudIsFieldHidden(const char* className, const char* fieldName);
// HUD_DEV_FORCE_GROUND_UNKNOWN=1: every ground state reads as unknown, as a field a CS2 update renamed would
// (measurement spec G5).
bool HudIsGroundUnknownForced();
// HUD_DEV_DRAWN=1, with the CSV logs on: hud-drawn.csv, a row per frame on the spectated player as it's about to be
// drawn, for finding the tick TrueView draws them at.
bool HudIsDrawnLogOn();
// HUD_DEV_EXEC="demo_gototick 20000;demo_timescale 2": the commands, queued when a demo starts, since the developer
// console may be off.
void HudRunDevCommands();
// HUD_DEV_GRAPH_DUMPS="129780:8,131000:8": the ticks to write the graph on (HudCsvWriteGraphDump), the first of each
// range and the ones after it, to compare a graph rebuilt after a seek with the one watching left.
bool HudIsGraphDumpTick(int tick);
