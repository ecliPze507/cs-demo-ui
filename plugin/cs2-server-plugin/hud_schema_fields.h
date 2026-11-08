#pragma once

// cs-demo-ui fields, appended to SCHEMA_FIELDS in schema.h. All optional: a field a CS2 update renames turns off the
// value that needs it (logged), never the upstream overlay.
//
// Names checked against cs2-dumper's client_dll.hpp and GameTracking-CS2's network dump (build 14193). The aim punch
// services (Rule P, hud_game_shot.h): the class and field names are in client.dll 1.41.9.6, and the demos network the
// same fields (m_pAimPunchServices.m_unpredictableBaseAngle and the like, read by tools/history).
#define HUD_SCHEMA_FIELDS(X)                                                                           \
    X(HUD_SERVER_VELOCITY, "CBaseEntity", "m_vecServerVelocity", true)                                 \
    X(HUD_CLIENT_VELOCITY, "CBaseEntity", "m_vecVelocity", true)                                       \
    X(HUD_ABS_VELOCITY, "CBaseEntity", "m_vecAbsVelocity", true)                                       \
    X(HUD_SIMULATION_TIME, "CBaseEntity", "m_flSimulationTime", true)                                  \
    X(HUD_INTERPOLATION_FRAME, "CBaseEntity", "m_ubInterpolationFrame", true)                          \
    X(HUD_LIFE_STATE, "CBaseEntity", "m_lifeState", true)                                              \
    X(HUD_VELOCITY_VECTOR_X, "CNetworkVelocityVector", "m_vecX", true)                                 \
    X(HUD_VELOCITY_VECTOR_Y, "CNetworkVelocityVector", "m_vecY", true)                                 \
    X(HUD_VELOCITY_VECTOR_Z, "CNetworkVelocityVector", "m_vecZ", true)                                 \
    X(HUD_QUANTIZED_FLOAT_VALUE, "CNetworkedQuantizedFloat", "m_Value", true)                          \
    X(HUD_WEAPON_SERVICES, "CBasePlayerPawn", "m_pWeaponServices", true)                               \
    X(HUD_ACTIVE_WEAPON, "CPlayer_WeaponServices", "m_hActiveWeapon", true)                            \
    X(HUD_ATTRIBUTE_MANAGER, "CEconEntity", "m_AttributeManager", true)                                \
    X(HUD_ATTRIBUTE_ITEM, "CAttributeContainer", "m_Item", true)                                       \
    X(HUD_ITEM_DEFINITION_INDEX, "CEconItemView", "m_iItemDefinitionIndex", true)                      \
    X(HUD_WEAPON_MODE, "CCSWeaponBase", "m_weaponMode", true)                                          \
    X(HUD_ACCURACY_PENALTY, "CCSWeaponBase", "m_fAccuracyPenalty", true)                               \
    X(HUD_RECOIL_INDEX, "CCSWeaponBase", "m_flRecoilIndex", true)                                      \
    X(HUD_LAST_SHOT_TIME, "CCSWeaponBase", "m_fLastShotTime", true)                                    \
    X(HUD_IS_SCOPED, "CCSPlayerPawn", "m_bIsScoped", true)                                             \
    X(HUD_VELOCITY_MODIFIER, "CCSPlayerPawn", "m_flVelocityModifier", true)                            \
    X(HUD_NETWORK_ORIGIN, "CGameSceneNode", "m_vecOrigin", true)                                       \
    X(HUD_ORIGIN_CELL_X, "CNetworkOriginCellCoordQuantizedVector", "m_cellX", true)                    \
    X(HUD_ORIGIN_CELL_Y, "CNetworkOriginCellCoordQuantizedVector", "m_cellY", true)                    \
    X(HUD_ORIGIN_CELL_Z, "CNetworkOriginCellCoordQuantizedVector", "m_cellZ", true)                    \
    X(HUD_ORIGIN_VEC_X, "CNetworkOriginCellCoordQuantizedVector", "m_vecX", true)                      \
    X(HUD_ORIGIN_VEC_Y, "CNetworkOriginCellCoordQuantizedVector", "m_vecY", true)                      \
    X(HUD_ORIGIN_VEC_Z, "CNetworkOriginCellCoordQuantizedVector", "m_vecZ", true)                      \
    X(HUD_CLIP, "CBasePlayerWeapon", "m_iClip1", true)                                                 \
    X(HUD_NEXT_ATTACK_TICK, "CBasePlayerWeapon", "m_nNextPrimaryAttackTick", true)                     \
    X(HUD_NEXT_ATTACK_RATIO, "CBasePlayerWeapon", "m_flNextPrimaryAttackTickRatio", true)              \
    X(HUD_GROUND_ENTITY, "CBaseEntity", "m_hGroundEntity", true)                                       \
    X(HUD_FLAGS, "CBaseEntity", "m_fFlags", true)                                                      \
    X(HUD_AIM_PUNCH_SERVICES, "CCSPlayerPawn", "m_pAimPunchServices", true)                            \
    X(HUD_PUNCH_BASE_ANGLE, "CCSPlayer_AimPunchServices", "m_unpredictableBaseAngle", true)            \
    X(HUD_PUNCH_BASE_TICK, "CCSPlayer_AimPunchServices", "m_unpredictableBaseTick", true)              \
    X(HUD_RECOIL_BASE_TICK, "CCSPlayer_AimPunchServices", "m_predictableBaseTick", true)               \
    X(HUD_RECOIL_BASE_INTERP, "CCSPlayer_AimPunchServices", "m_predictableBaseTickInterpAmount", true) \
    X(HUD_GAME_RULES, "CCSGameRulesProxy", "m_pGameRules", true)                                       \
    X(HUD_ROUND_START_COUNT, "CCSGameRules", "m_nRoundStartCount", true)                               \
    X(HUD_TOTAL_ROUNDS_PLAYED, "CCSGameRules", "m_totalRoundsPlayed", true)                            \
    X(HUD_WARMUP_PERIOD, "CCSGameRules", "m_bWarmupPeriod", true)                                      \
    X(HUD_FREEZE_PERIOD, "CCSGameRules", "m_bFreezePeriod", true)                                      \
    X(HUD_TICK_BASE, "CBasePlayerController", "m_nTickBase", true)
