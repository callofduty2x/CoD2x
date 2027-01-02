/*
 * Which cvars of a config are used, also when they are not registered at the moment (config_editor.cpp).
 *
 * A registered cvar is always known. But the original game registers many cvars later: when a map is loaded, in a match, by
 * a command. So all the cvars of the original game are listed here: the names of all the calls of Dvar_Register* in
 * CoD2MP_s.exe 1.3 and gfx_d3d_mp_x86_s.dll. These files do not change, only the patches of CoD2x can change what they
 * register. The cvars of CoD2x are registered at the start (in *_init), so they are not listed.
 *
 * The rules for a new, removed or patched cvar are in .claude/skills/cod2x-cvars/SKILL.md, tests/test_config_editor.py
 * checks that no line of a config made by the game is marked.
 */

#include "config_editor_internal.h"

#include <string.h>

// Not listed, CoD2x does not let the game register them anymore:
//   loc_forceEnglish    replaced by loc_textLanguage (language.cpp)
static const char* const config_editor_originalCvars[] = {
    "activeAction",
    "bg_aimSpreadMoveSpeedThreshold", "bg_bobAmplitudeDucked", "bg_bobAmplitudeProne", "bg_bobAmplitudeStanding", "bg_bobMax",
    "bg_fallDamageMaxHeight", "bg_fallDamageMinHeight", "bg_foliagesnd_fastinterval", "bg_foliagesnd_maxspeed",
    "bg_foliagesnd_minspeed", "bg_foliagesnd_resetinterval", "bg_foliagesnd_slowinterval", "bg_ladder_yawcap",
    "bg_prone_yawcap", "bg_swingSpeed",

    "cg_blood", "cg_brass", "cg_centerPrintY", "cg_centertime", "cg_chatHeight", "cg_chatTime", "cg_connectionIconSize",
    "cg_constantSizeHeadIcons", "cg_crosshairAlpha", "cg_crosshairAlphaMin", "cg_crosshairDynamic", "cg_crosshairEnemyColor",
    "cg_cursorHints", "cg_debugevents", "cg_debugposition", "cg_descriptiveText", "cg_draw2D", "cg_drawBreathHint",
    "cg_drawCrosshair", "cg_drawCrosshairNames", "cg_drawCrosshairNamesPosX", "cg_drawCrosshairNamesPosY", "cg_drawFPS",
    "cg_drawGameMessages", "cg_drawGun", "cg_drawHealth", "cg_drawLagometer", "cg_drawMantleHint", "cg_drawMaterial",
    "cg_drawScriptUsage", "cg_drawSnapshot", "cg_drawSoundOverlay", "cg_drawTurretCrosshair", "cg_dumpAnims", "cg_errordecay",
    "cg_footsteps", "cg_fov", "cg_fovMin", "cg_fovScale", "cg_gameBoldMessageWidth", "cg_gameMessageWidth", "cg_gun_move_f",
    "cg_gun_move_minspeed", "cg_gun_move_r", "cg_gun_move_rate", "cg_gun_move_u", "cg_gun_ofs_f", "cg_gun_ofs_r",
    "cg_gun_ofs_u", "cg_gun_x", "cg_gun_y", "cg_gun_z", "cg_headIconMinScreenRadius", "cg_hintFadeTime", "cg_hudChatPosition",
    "cg_hudCompassMaxRange", "cg_hudCompassMinRadius", "cg_hudCompassMinRange", "cg_hudCompassSize",
    "cg_hudCompassSoundPingFadeTime", "cg_hudCompassSpringyPointers", "cg_hudDamageIconHeight", "cg_hudDamageIconInScope",
    "cg_hudDamageIconOffset", "cg_hudDamageIconTime", "cg_hudDamageIconWidth", "cg_hudGrenadeIconHeight",
    "cg_hudGrenadeIconInScope", "cg_hudGrenadeIconMaxHeight", "cg_hudGrenadeIconMaxRange", "cg_hudGrenadeIconOffset",
    "cg_hudGrenadeIconWidth", "cg_hudGrenadePointerHeight", "cg_hudGrenadePointerPivot", "cg_hudGrenadePointerPulseFreq",
    "cg_hudGrenadePointerPulseMax", "cg_hudGrenadePointerPulseMin", "cg_hudGrenadePointerWidth", "cg_hudObjectiveMaxRange",
    "cg_hudObjectiveMinAlpha", "cg_hudObjectiveMinHeight", "cg_hudProneY", "cg_hudSayPosition", "cg_hudStanceFlash",
    "cg_hudStanceHintPrints", "cg_marks", "cg_marksLimit", "cg_nopredict", "cg_noTaunt", "cg_predictItems",
    "cg_scoreboardBannerHeight", "cg_scoreboardItemHeight", "cg_scoreboardScrollStep", "cg_scriptIconSize", "cg_shock_mouse",
    "cg_shock_mouse_fadeTime", "cg_shock_mouse_maxpitchspeed", "cg_shock_mouse_maxyawspeed",
    "cg_shock_mouse_sensitivityscale", "cg_shock_screenBlendFadeTime", "cg_shock_screenBlendTime", "cg_shock_sound",
    "cg_shock_soundDryLevel", "cg_shock_soundFadeInTime", "cg_shock_soundFadeOutTime", "cg_shock_soundLoopEndDelay",
    "cg_shock_soundLoopFadeTime", "cg_shock_soundModEndDelay", "cg_shock_soundRoomType", "cg_shock_soundWetLevel",
    "cg_shock_viewKickPeriod", "cg_shock_viewKickRadius", "cg_shock_volume_announcer", "cg_shock_volume_auto",
    "cg_shock_volume_auto2d", "cg_shock_volume_body", "cg_shock_volume_item", "cg_shock_volume_local", "cg_shock_volume_menu",
    "cg_shock_volume_music", "cg_shock_volume_shellshock", "cg_shock_volume_voice", "cg_shock_volume_weapon", "cg_showmiss",
    "cg_subtitleCharHeight", "cg_subtitleMinTime", "cg_subtitlePosX", "cg_subtitlePosY", "cg_subtitles",
    "cg_subtitleWidthStandard", "cg_subtitleWidthWidescreen", "cg_teamChatsOnly", "cg_thirdPerson", "cg_thirdPersonAngle",
    "cg_thirdPersonRange", "cg_tracerchance", "cg_tracerlength", "cg_tracerScale", "cg_tracerScaleDistRange",
    "cg_tracerScaleMinDist", "cg_tracerSpeed", "cg_tracerwidth", "cg_viewsize", "cg_voiceIconSize", "cg_voiceSpriteTime",
    "cg_weaponCycleDelay", "cg_weaponleftbone", "cg_weaponrightbone", "cg_youInKillCamSize",

    "cl_allowDownload", "cl_analog_attack_threshold", "cl_anglespeedkey", "cl_anonymous", "cl_avidemo", "cl_bypassMouseInput",
    "cl_connectTimeout", "cl_forceavidemo", "cl_freelook", "cl_freezeDemo", "cl_ingame", "cl_maxpackets", "cl_maxPing",
    "cl_motdString", "cl_mouseAccel", "cl_nodelta", "cl_noprint", "cl_packetdup", "cl_paused", "cl_pitchspeed",
    "cl_profileTextHeight", "cl_punkbuster", "cl_serverStatusResendTime", "cl_showmouserate", "cl_shownet", "cl_shownuments",
    "cl_showSend", "cl_showServerCommands", "cl_showTimeDelta", "cl_stanceHoldTime", "cl_talking", "cl_timeout",
    "cl_updateavailable", "cl_updatefiles", "cl_updateoldversion", "cl_updateversion", "cl_voice", "cl_wwwDownload",
    "cl_yawspeed",

    "com_animCheck", "com_errorMessage", "com_errorTitle", "com_expectedHunkUsage", "com_hunkMegs", "com_introPlayed",
    "com_isNotice", "com_maxfps", "com_playerProfile", "com_recommendedSet", "com_statmon",
    "con_boldgamemessagetime", "con_gamemessagetime", "con_inputBoxColor", "con_inputHintBoxColor", "con_minicon",
    "con_miniconlines", "con_minicontime", "con_outputBarColor", "con_outputSliderColor", "con_outputWindowColor",
    "con_restricted",

    "dedicated", "developer", "developer_script", "fixedtime", "friction",
    "fs_basegame", "fs_basepath", "fs_cdpath", "fs_copyfiles", "fs_debug", "fs_game", "fs_homepath", "fs_ignoreLocalized",
    "fs_restrict", "fs_useOldAssets",
    "fx_count", "fx_cull", "fx_debug", "fx_debugBolt", "fx_draw", "fx_enable", "fx_freeze", "fx_profile", "fx_sort",
    "fx_visMinTraceDist",

    "g_allowVote", "g_antilag", "g_banIPs", "g_clonePlayerMaxVelocity", "g_deadChat", "g_debugBullets", "g_debugDamage",
    "g_debugLocDamage", "g_dropForwardSpeed", "g_dropUpSpeedBase", "g_dropUpSpeedRand", "g_dumpAnims", "g_friendlyfireDist",
    "g_friendlyNameDist", "g_gametype", "g_gravity", "g_inactivity", "g_knockback", "g_listEntity", "g_log", "g_logSync",
    "g_mantleBlockTimeBuffer", "g_maxDroppedWeapons", "g_motd", "g_no_script_spam", "g_oldVoting", "g_password",
    "g_playerCollisionEjectSpeed", "g_ScoresBanner_Allies", "g_ScoresBanner_Axis", "g_ScoresBanner_None",
    "g_ScoresBanner_Spectators", "g_smoothClients", "g_speed", "g_synchronousClients", "g_TeamColor_Allies",
    "g_TeamColor_Axis", "g_TeamName_Allies", "g_TeamName_Axis", "g_useholdspawndelay", "g_useholdtime",
    "g_voiceChatTalkingDuration", "g_voteAbstainWeight", "g_weaponAmmoPools",
    "gamedate", "gamename", "gfx_driver",

    "hud_deathQuoteFadeTime", "hud_enable", "hud_fade_ammodisplay", "hud_fade_compass", "hud_fade_healthbar",
    "hud_fade_offhand", "hud_fade_stance", "hud_fadeout_speed", "hud_flash_period_offhand", "hud_flash_time_offhand",
    "hud_health_pulserate_critical", "hud_health_pulserate_injured", "hud_health_startpulse_critical",
    "hud_health_startpulse_injured", "hud_healthOverlay_phaseEnd_pulseDuration", "hud_healthOverlay_phaseEnd_toAlpha",
    "hud_healthOverlay_phaseOne_pulseDuration", "hud_healthOverlay_phaseThree_pulseDuration",
    "hud_healthOverlay_phaseThree_toAlphaMultiplier", "hud_healthOverlay_phaseTwo_pulseDuration",
    "hud_healthOverlay_phaseTwo_toAlphaMultiplier", "hud_healthOverlay_pulseStart", "hud_healthOverlay_regenPauseTime",

    "in_mouse", "inertiaAngle", "inertiaDebug", "inertiaMax", "input_viewSensitivity",
    "jump_height", "jump_ladderPushVel", "jump_slowdownEnable", "jump_spreadAdd", "jump_stepSize",
    "loc_language", "loc_translate", "loc_warnings", "loc_warningsAsErrors", "logfile",
    "m_filter", "m_forward", "m_pitch", "m_side", "m_yaw",
    "mantle_check_angle", "mantle_check_radius", "mantle_check_range", "mantle_debug", "mantle_enable", "mantle_view_yawcap",
    "mapname", "motd", "mss_3d_provider", "mss_q3fs", "name",
    "net_ip", "net_lanauthorize", "net_noipx", "net_noudp", "net_port", "net_profile", "net_showprofile", "net_socksEnabled",
    "net_socksPassword", "net_socksPort", "net_socksServer", "net_socksUsername", "nextdemo", "nextmap",
    "packetDebug", "password",

    "player_adsExitDelay", "player_backSpeedScale", "player_breath_fire_delay", "player_breath_gasp_lerp",
    "player_breath_gasp_scale", "player_breath_gasp_time", "player_breath_hold_lerp", "player_breath_hold_time",
    "player_breath_snd_delay", "player_breath_snd_lerp", "player_dmgtimer_flinchTime", "player_dmgtimer_maxTime",
    "player_dmgtimer_minScale", "player_dmgtimer_stumbleTime", "player_dmgtimer_timePerPoint", "player_footstepsThreshhold",
    "player_meleeHeight", "player_meleeRange", "player_meleeWidth", "player_moveThreshhold", "player_scopeExitOnDamage",
    "player_spectateSpeedScale", "player_strafeSpeedScale", "player_toggleBinoculars", "player_turnAnims",
    "player_view_pitch_down", "player_view_pitch_up", "protocol",

    "r_aaAlpha", "r_aaSamples", "r_anisotropy", "r_aspectRatio", "r_autopriority", "r_blur", "r_clearColor", "r_clearColor2",
    "r_colorMap", "r_cosinePowerMapShift", "r_debugEntCounts", "r_debugShader", "r_depthPrepassModels", "r_displayRefresh",
    "r_distortion", "r_dlightLimit", "r_drawBModels", "r_drawDecals", "r_drawEntities", "r_drawPrimCap", "r_drawPrimFloor",
    "r_drawSModels", "r_drawSun", "r_drawWater", "r_drawWorld", "r_drawXModels", "r_fog", "r_forceLod", "r_fullbright",
    "r_fullscreen", "r_gamma", "r_glow", "r_glowBloomCutoff", "r_glowBloomDesaturation", "r_glowBloomIntensity0",
    "r_glowBloomIntensity1", "r_glowRadius0", "r_glowRadius1", "r_glowSkyBleedIntensity0", "r_glowSkyBleedIntensity1",
    "r_gpuSync", "r_highLodDist", "r_ignore", "r_ignorehwgamma", "r_inGameVideo", "r_lightMap", "r_lightTweakAmbient",
    "r_lightTweakAmbientColor", "r_lightTweakDiffuseFraction", "r_lightTweakSunColor", "r_lightTweakSunDiffuseColor",
    "r_lightTweakSunDirection", "r_lightTweakSunLight", "r_lockPvs", "r_lodBias", "r_lodScale", "r_logFile", "r_lowestLodDist",
    "r_lowLodDist", "r_mediumLodDist", "r_mode", "r_monitor", "r_multiGpu", "r_norefresh", "r_normalMap",
    "r_objectiveColorDx7Max", "r_objectiveColorDx7Min", "r_optimize", "r_optimizeLightmaps", "r_optimizeXModels",
    "r_outdoorAwayBias", "r_outdoorDownBias", "r_outdoorFeather", "r_overbrightBits", "r_picmip", "r_picmip_bump",
    "r_picmip_manual", "r_picmip_spec", "r_polygonOffsetBias", "r_polygonOffsetScale", "r_portalBevels", "r_portalBevelsOnly",
    "r_portalFineCull", "r_portalMinClipArea", "r_portalWalkLimit", "r_pvsStats", "r_railCoreWidth", "r_rendererInUse",
    "r_rendererPreference", "r_showFbColorDebug", "r_showFloatZDebug", "r_showGroundLit", "r_showLightGrid",
    "r_showMissingLightGrid", "r_showPortals", "r_showSModelNames", "r_showSurfCounts", "r_showTriCounts", "r_showTris",
    "r_showVertCounts", "r_singleCell", "r_skinCache", "r_skipBackEnd", "r_skipPvs", "r_smc_enable", "r_smp_backend",
    "r_smp_backend_allowed", "r_specularColorScale", "r_specularMap", "r_sse_skinning", "r_sun_from_dvars", "r_sun_fx_position",
    "r_sunblind_fadein", "r_sunblind_fadeout", "r_sunblind_max_angle", "r_sunblind_max_darken", "r_sunblind_min_angle",
    "r_sunflare_fadein", "r_sunflare_fadeout", "r_sunflare_max_alpha", "r_sunflare_max_angle", "r_sunflare_max_size",
    "r_sunflare_min_angle", "r_sunflare_min_size", "r_sunflare_shader", "r_sunglare_fadein", "r_sunglare_fadeout",
    "r_sunglare_max_angle", "r_sunglare_max_lighten", "r_sunglare_min_angle", "r_sunsprite_shader", "r_sunsprite_size",
    "r_swapInterval", "r_testFill", "r_testFillEnable", "r_testTransform", "r_textureMode", "r_vc_makelog", "r_vc_showlog",
    "r_xdebug", "r_zfar", "r_zFeather", "r_znear", "r_znear_depthhack", "rate", "rcon_password",

    "sc_blur", "sc_count", "sc_debugCasterCount", "sc_debugReceiverCount", "sc_enable", "sc_fadeRange", "sc_length",
    "sc_offscreenCasterLodBias", "sc_offscreenCasterLodScale", "sc_shadowInRate", "sc_shadowOutRate", "sc_showDebug",
    "sc_showOverlay", "sc_wantCount", "sc_wantCountMargin", "sensitivity",
    "server1", "server2", "server3", "server4", "server5", "server6", "server7", "server8", "server9", "server10", "server11",
    "server12", "server13", "server14", "server15", "server16",
    "shortversion", "showdrop", "showpackets", "snaps",
    "snd_bits", "snd_enable2D", "snd_enable3D", "snd_enableReverb", "snd_enableStream", "snd_errorOnMissing", "snd_khz",
    "snd_slaveFadeTime", "snd_stereo", "snd_touchStreamFilesOnLoad", "snd_volume", "stopspeed",

    "sv_allowAnonymous", "sv_allowDownload", "sv_allowedClan1", "sv_allowedClan2", "sv_cheats", "sv_debugRate",
    "sv_debugReliableCmds", "sv_disableClientConsole", "sv_floodProtect", "sv_fps", "sv_hostname", "sv_iwdNames", "sv_iwds",
    "sv_keywords", "sv_kickBanTime", "sv_mapname", "sv_mapRotation", "sv_mapRotationCurrent", "sv_maxclients", "sv_maxPing",
    "sv_maxRate", "sv_minPing", "sv_packet_info", "sv_padPackets", "sv_paused", "sv_privateClients", "sv_privatePassword",
    "sv_punkbuster", "sv_pure", "sv_reconnectlimit", "sv_referencedIwdNames", "sv_referencedIwds", "sv_running", "sv_serverid",
    "sv_showAverageBPS", "sv_showCommands", "sv_timeout", "sv_voice", "sv_voiceQuality", "sv_wwwBaseURL",
    "sv_wwwDlDisconnected", "sv_wwwDownload", "sv_zombietime",
    "sys_configSum", "sys_cpuGHz", "sys_gpu", "sys_SSE", "sys_sysMB", "timescale",

    "ui_bigFont", "ui_browserFriendlyfire", "ui_browserKillcam", "ui_browserMod", "ui_browserShowDedicated",
    "ui_browserShowEmpty", "ui_browserShowFull", "ui_browserShowNoPassword", "ui_browserShowPassword",
    "ui_browserShowPunkBuster", "ui_browserShowPure", "ui_currentMap", "ui_currentNetMap", "ui_dedicated", "ui_extraBigFont",
    "ui_favorite_message", "ui_gametype", "ui_joinGametype", "ui_languagechanged", "ui_mousePitch", "ui_multiplayer",
    "ui_Name", "ui_netGametype", "ui_netGametypeName", "ui_netSource", "ui_playerProfileAlreadyChosen",
    "ui_playerProfileCount", "ui_playerProfileNameNew", "ui_playerProfileSelected", "ui_serverStatusTimeOut", "ui_smallFont",

    "version", "vid_xpos", "vid_ypos", "viewlog", "voice_deadChat", "voice_global", "voice_localEcho",
    // Not registered now, but kept: the voice chat is disabled only until it is fixed (hook.cpp, 0x004b8dd0)
    "winvoice_mic_mute", "winvoice_mic_reclevel", "winvoice_mic_scaler", "winvoice_save_voice",

    // CoD2x, never registered: the film tweaks of a map, r_filmTweakMap_<map> (filmtweak_maps.cpp), '*' = any end
    "r_filmTweakMap_*",
    NULL
};

// Logins and the progress of the players that jump mods keep in the config, '*' = any end
static const char* const config_editor_modCvars[] = {
    "JumpersHeavenChallenge_*",
    "JumpersHeavenLogin",
    "j4lChallenge_*",
    "j4lLogin",
    "zk_login",
    NULL
};


static bool config_editor_isInList(const char* const* list, const char* name)
{
    for (int i = 0; list[i]; i++) {
        size_t length = strlen(list[i]);
        bool isPrefix = list[i][length - 1] == '*';
        if (isPrefix ? _strnicmp(list[i], name, length - 1) == 0 : _stricmp(list[i], name) == 0)
            return true;
    }
    return false;
}

/** True for a cvar of the original game, also when it is not registered yet. */
bool config_editor_isOriginalCvar(const char* name)
{
    return config_editor_isInList(config_editor_originalCvars, name);
}

bool config_editor_isModCvar(const char* name)
{
    return config_editor_isInList(config_editor_modCvars, name);
}
