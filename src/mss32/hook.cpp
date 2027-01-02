#include "hook.h"

#include <winsock2.h> // must be called before windows.h to fix warning about winsock2.h
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "shared.h"
#include "admin.h"
#include "registry.h"
#include "url_protocol.h"
#include "affinity.h"
#include "timer.h"
#include "frame_limiter.h"
#include "fpstune.h"
#include "hotreload.h"
#include "exception.h"
#include "freeze.h"
#include "window.h"
#include "rinput.h"
#include "mouse.h"
#include "competitive.h"
#include "console.h"
#include "cgame.h"
#include "updater.h"
#include "hwid.h"
#include "zipcache.h"
#include "radar.h"
#include "lagometer.h"
#include "system_load.h"
#include "system_trace.h"
#include "drawing.h"
#include "head.h"
#include "text.h"
#include "charset.h"
#include "chat.h"
#include "editfield.h"
#include "editfield_number.h"
#include "font.h"
#include "renderer.h"
#include "filmtweak.h"
#include "filmtweak_maps.h"
#include "picture.h"
#include "ownerdraw.h"
#include "menu_dvar.h"
#include "menu_disabled.h"
#include "menu_footer.h"
#include "menu_list.h"
#include "menu_keyword.h"
#include "teamcolor.h"
#include "teams.h"
#include "client_data.h"
#include "context_menu.h"
#include "scoreboard.h"
#include "ownerdraw_color_picker.h"
#include "ownerdraw_release_notes.h"
#include "fps.h"
#include "ownerdraw_text_md.h"
#include "ownerdraw_web_image.h"
#include "language.h"
#include "master_server.h"
#include "server_browser.h"
#include "error.h"
#include "downloading.h"
#include "demo.h"
#include "demo_browser.h"
#include "version_select.h"
#include "config_editor.h"
#include "custom_binds.h"
#include "menu_binds.h"
#include "vmix.h"
#include "debug.h"
#include "debug_pipe.h"
#include "debug_input.h"
#include "debug_screenshot.h"
#include "module_detection.h"
#include "xray.h"
#include "dvar_print.h"
#include "crosshair.h"
#include "menu_soundloopdvar.h"
#include "menu_background.h"
#include "menu_files.h"
#include "../shared/iwd.h"
#include "../shared/common.h"
#include "../shared/server.h"
#include "../shared/player_name.h"
#include "../shared/localization.h"
#include "../shared/dvar.h"
#include "../shared/game.h"
#include "../shared/animation.h"
#include "../shared/cod2_dvars.h"
#include "../shared/gsc.h"
#include "../shared/match.h"
#include "../shared/weapons.h"
#include "../shared/wallbang.h"
#include "../shared/punkbuster.h"

HMODULE hModule;
unsigned int gfx_module_addr;
bool hook_hotreload_init = false;
volatile unsigned int hook_comFrameCount = 0;   // number of started frames (crash report)
volatile bool hook_insideComFrame = false;      // true while a frame is running (crash report)


/**
 * CL_Frame
 * Is called in the main loop every frame after processing events for client
 */
void hook_CL_Frame() 
{
    int time;
    ASM( movr, time, "esi" );

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x0040f850, 0, ESI(time));
}

/**
 * Com_Frame
 * Is called in the main loop every frame.
 */
void hook_Com_Frame()
{
    // Not logged with logger_add, two messages per frame would push everything else out of the log ring buffer
    hook_comFrameCount++;
    hook_insideComFrame = true;

    #if DEBUG
        // First frame from newly loaded DLL, we need to initialize
        if (hook_hotreload_init) {
            hook_hotreload_init = false;
            
            hook_Com_Init("");

            hook_gfxDll();
        }

        // New DLL is requested to be loaded, unload the old one and load the new one
        if (hotreload_requested) {
            
            // Unloading
            hotreload_unload();
            downloading_unload();
            updater_unload();
            exception_unload();
            debug_unload();
            debug_pipe_unload();
            debug_input_unload();
            debug_screenshot_unload();
            window_unload();
            common_unload();
            weapons_unload();
            radar_unload();
            demo_unload();
            demo_browser_unload();
            editfield_number_unload();
            text_unload();
            rinput_unload();
            renderer_unload();      // first of the renderer modules - waits for the render thread and removes the hooks
            xray_unload();
            filmtweak_unload();
            lagometer_unload();
            fpstune_unload();
            frame_limiter_unload();
            freeze_unload();
            system_load_unload();   // after the modules that use them: stops their threads
            system_trace_unload();

            hotreload_loadDLL();
            hook_insideComFrame = false;
            return;
        }
    #endif

    // Only for client
    if (dedicated->value.integer == 0) {
        text_frame();
        renderer_frame();
        filmtweak_maps_frame();     // before filmtweak: sets the cvars to the values of the map
        filmtweak_frame();
        picture_frame();
        ownerdraw_web_image_frame();
        ownerdraw_text_md_frame();
        ownerdraw_release_notes_frame();
        font_frame();
        language_frame();
        competitive_frame();
        cgame_frame();
        client_data_frame();    // before the modules that use the data
        teams_frame();
        scoreboard_frame();
        context_menu_frame();
        server_browser_frame();
        demo_browser_frame();
        version_select_frame();
        downloading_frame();
        custom_binds_frame();
        config_editor_frame();
        menu_background_frame();
        menu_files_frame();
        xray_frame();
        lagometer_frame();
        fpstune_frame();
        dvar_print_frame();
        debug_input_frame();    // debug builds only
        debug_screenshot_frame();   // debug builds only
    }

    // Shared & Server
    exception_frame();
    module_detection_frame();
    debug_frame();
    freeze_frame();
    updater_frame();
    hwid_frame();
    window_frame();
    gsc_frame();
    match_frame();
    registry_frame();      // called as last so other modules can handle version changes
    teamcolor_frame();
    iwd_frame();
    radar_frame();
    demo_frame();
    vmix_frame();
    timer_frame();
    frame_limiter_frame();
    affinity_frame();
    debug_pipe_frame();     // last: a Com_Error in a pipe command does not skip the other modules (debug builds only)

    // Call the original function
    ASM_CALL(RETURN_VOID, 0x00434f70);

    hook_insideComFrame = false;
}


/**
 * ExitProcess
 *  - Is called at the end of exit() of the game: quit, closed window, fatal error. All DLLs still work here, in DllMain
 *    (DLL_PROCESS_DETACH) the ones loaded after this one are shut down already.
 *  - Is not called when our own code calls ExitProcess (updater, fatal error of DirectX, ...)
 *  - stdcall, the callee pops the argument
 */
static void WINAPI hook_ExitProcess(UINT status) {
    system_trace_stop(); // of a running lagometer recording

    ExitProcess(status);
}


/**
 * Patch the function that loads gfx_d3d_mp_x86_s.dll
 * Is called only is dedicated = 0
 */
int hook_gfxDll() {
    logger_add("Loading gfx_d3d_mp_x86_s.dll...");

    // Call the original function
	int ret = ((int ( *)())0x00464e80)();

    // Get address of gfx_d3d_mp_x86_s.dll module stored at 0x00d53e80
    gfx_module_addr = (unsigned int)(*(HMODULE*)0x00d53e80);
    if (gfx_module_addr == 0) {
        SHOW_ERROR("Failed to read module handle of gfx_d3d_mp_x86_s.dll.");
        ExitProcess(EXIT_FAILURE);
    }

    ///////////////////////////////////////////////////////////////////
    // Patch gfx_d3d_mp_x86_s.dll
    ///////////////////////////////////////////////////////////////////

    window_rendered();
    updater_renderer();
    renderer_rendered();
    xray_rendered();
    filmtweak_rendered();

    // Fix LOD
    //r_lodScale = Dvar_RegisterFloat("r_lodScale", 1f, 1f, 4f, DVAR_CHEAT | DVAR_RENDERER);
    patch_float(gfx_module_addr + 0x000acb4 + 1, 1.0f); // r_lodScale default value,    originally 1.0f
    patch_float(gfx_module_addr + 0x000acaf + 1, 0.0f); // r_lodScale min value,        originally 1.0f
    patch_float(gfx_module_addr + 0x000acaa + 1, 1.0f); // r_lodScale max value,        originally 4.0f
    patch_int32(gfx_module_addr + 0x000aca5 + 1, (DVAR_ARCHIVE | DVAR_RENDERER)); // r_lodScale flags, originally DVAR_CHEAT | DVAR_RENDERER

    // Saved to the config, they are set in the Graphics menu (Performance)
    patch_int32(gfx_module_addr + 0x000ac44 + 1, (DVAR_ARCHIVE | DVAR_RENDERER)); // r_gpuSync flags, originally DVAR_RENDERER
    patch_int32(gfx_module_addr + 0x000ac60 + 1, (DVAR_ARCHIVE | DVAR_RENDERER)); // r_multiGpu flags, originally DVAR_RENDERER
    // Colors of the objectives (the bomb, ...) of the DX7 renderer, a pulse between them; DX9 has them in its shader
    // (materials/shaders/objective_base.hlsl)
    patch_int32(gfx_module_addr + 0x000b0dc + 1, (DVAR_ARCHIVE | DVAR_RENDERER)); // r_objectiveColorDx7Min flags, originally DVAR_RENDERER
    patch_int32(gfx_module_addr + 0x000b102 + 1, (DVAR_ARCHIVE | DVAR_RENDERER)); // r_objectiveColorDx7Max flags, originally DVAR_RENDERER

    logger_add("File gfx_d3d_mp_x86_s.dll loaded successfully.");

    return ret;
}



/**
 * CL_Init
 *  - Is called in Com_Init after inicialization of:
 *    - common cvars (dedicated, net, version, com_maxfps, developer, timescale, shortversion, ...)
 *    - commands (exec, quit, wait, bind, ...)
 *    - network system
 *    - SV_Init
 *    - NET_Init
 *  - Is called only if dedicated = 0
 *  - Original function:
 *    - registers cvars like cl_*, cg_*, fx_*, sensitivity, name, ...
 *    - registers commands like vid_restart, connect, record, ...
 *    - calls auto-update server
 *    - init renderer (loads gfx_d3d_mp_x86_s.dll)
 */
void hook_CL_Init() {
    logger_add("CL_Init starting...");
    
    #if DEBUG
    hotreload_init();
    #endif

    // Client
    error_init();       // reporting errors and crashes
    hwid_init(); 
    window_init();      // depends on being called before gfx dll is loaded
    rinput_init();
    mouse_init();
    competitive_init();
    console_init();
    cgame_init();
    master_server_init();
    server_browser_init();
    match_init_client();
    drawing_init();
    head_init();
    text_init();
    fps_init();         // before filmtweak: end frame callbacks run in this order, r_gamma must cover the FPS counter
    filmtweak_init();
    filmtweak_maps_init();
    picture_init();
    ownerdraw_release_notes_init();
    language_init();
    font_init();
    radar_init();
    teamcolor_init();
    client_data_init();
    teams_init();
    scoreboard_init();
    context_menu_init();
    editfield_number_init();
    crosshair_init();
    menu_soundloopdvar_init();
    menu_background_init();
    ownerdraw_color_picker_init();
    demo_init();
    demo_browser_init();
    version_select_init();
    downloading_init();
    custom_binds_init();
    config_editor_init();
    vmix_init();
    xray_init();
    lagometer_init();
    system_trace_init();    // stops a kernel trace left by a game that crashed while recording the lagometer
    fpstune_init();
    debug_input_init(); // debug builds only: test input commands (aim, move, key, type, click)
    debug_screenshot_init(); // debug builds only: debug_screenshot command (back buffer into a BMP)

    if (!DLL_HOTRELOAD) {
        ASM_CALL(RETURN_VOID, 0x00410a10);
    }

    console_setup(); // before the first frame, the prints did not set up the console with cl_noprint 1
    text_frame(); // the renderer is loaded, draw the loading screen with CoD2x text codes

    logger_add("CL_Init finished.");
}


/**
 * SV_Init
 *  - Is called in Com_Init after inicialization of:
 *    - splash screen
 *    - parse command line arguments
 *    - common cvars (dedicated, net, version, com_maxfps, developer, timescale, shortversion, net_*, ...)
 *    - commands (exec, quit, wait, bind, ...)
 *    - file system initialization (loading iwd files, reading registry cdkey)
 *  - Original function registers cvars like sv_*
 *  - Network is not initialized yet!
 */
void hook_SV_Init() {
    logger_add("SV_Init starting...");

    // Shared & Server 
    freeze_init();
    weapons_init();
    wallbang_init();
    common_init();
    server_init();
    dvar_init();
    updater_init();
    game_init();
    animation_init();
    match_init();
    iwd_init();

    if (!DLL_HOTRELOAD) {
        ASM_CALL(RETURN_VOID, 0x004596d0);
    }

    logger_add("SV_Init finished.");
}


/**
 * Com_Init
 * Is called in main function when the game is started. Is called only once on game start.
 */
void hook_Com_Init(const char* cmdline) {
    logger_add("Com_Init starting...");

    Com_Printf("Command line: '%s'\n", cmdline);

    exception_init();   // sending thru NET will work after Com_Init is called and updater is initialized
    hwid_preload();     // reads the hardware in a thread while the files are loaded, hwid_init (CL_Init) waits for it
    module_detection_init();
    affinity_init();
    timer_init();
    frame_limiter_init();
    debug_init();
    debug_pipe_init();  // debug builds only: control pipe for automated tests
    admin_init();      // Must be called before file system initialization
    registry_init();   // Must be called before cdkey registry reading
    url_protocol_init(); // Must be called before reading cmdline, so we can handle cod2x:// URL protocol
    gsc_init();

    // Call the original function
    if (!DLL_HOTRELOAD) {
        ASM_CALL(RETURN_VOID, 0x00434460, 1, PUSH(cmdline));
    } else {
        hook_SV_Init();
        if (dedicated->value.integer == 0)
            hook_CL_Init();
    }

    common_printInfo();

    logger_add("Com_Init finished.");
}


/**
 * Patch the CoD2MP_s.exe executable
 */
bool hook_patch() {
    logger_add("Patching CoD2MP_s.exe...");

    hModule = GetModuleHandle(NULL);
    if (hModule == NULL) {
        SHOW_ERROR("Failed to get module handle of current process.");
        return FALSE;
    }

    ///////////////////////////////////////////////////////////////////
    // Patch CoD2MP_s.exe
    ///////////////////////////////////////////////////////////////////

    // Patch function calls
    patch_call(0x00434a66, (unsigned int)hook_Com_Init);
    patch_call(0x00434860, (unsigned int)hook_SV_Init);
    patch_call(0x004348b4, (unsigned int)hook_CL_Init);
    patch_call(0x00435282, (unsigned int)hook_Com_Frame);
    patch_call(0x0043506a, (unsigned int)hook_CL_Frame);
    patch_call(0x004102b5, (unsigned int)hook_gfxDll);
    patch_nop(0x0057cf1e, 6); // call [ExitProcess] in __crtExitProcess (0057cef5), 6 bytes
    patch_call(0x0057cf1e, (unsigned int)hook_ExitProcess);

    // Crash handler first, so crashes during the rest of the game start are reported
    exception_patch();

    // Patch client side
    error_patch();
    freeze_patch();
    window_patch();
    rinput_patch();
    mouse_patch();
    competitive_patch();
    console_patch();
    debug_pipe_patch(); // debug builds only
    cgame_patch();
    updater_patch();
    master_server_patch();
    server_browser_patch();
    demo_browser_patch();
    downloading_patch();
    drawing_patch();
    head_patch();
    text_patch();
    ownerdraw_patch();
    menu_dvar_patch();
    menu_disabled_patch();
    menu_footer_patch();
    menu_list_patch();
    menu_binds_patch();
    menu_keyword_patch();
    teamcolor_patch();
    client_data_patch();
    scoreboard_patch();
    crosshair_patch();
    menu_soundloopdvar_patch();
    menu_background_patch();
    menu_files_patch();
    fps_patch();
    charset_patch();
    chat_patch();
    editfield_patch();
    language_patch();   // also language_str, language_assets and language_message
    font_patch();
    radar_patch();
    lagometer_patch();
    demo_patch();
    vmix_patch();
    xray_patch();
    dvar_print_patch();

    weapons_patch();
    wallbang_patch();
    // Patch server side
    common_patch();
    server_patch();
    player_name_patch();
    localization_patch();
    game_patch();
    dvar_patch();
    animation_patch();
    gsc_patch();
    iwd_patch();
    zipcache_patch();
    punkbuster_patch();


    // Patch black screen / long loading on game startup
    // Caused by Windows Mixer loading
    // For some reason function mixerGetLineInfoA() returns a lot of connections, causing it to loop for a long time
    // Disable whole function registering microphone functionalities by placing return at the beginning
    patch_byte(0x004b8dd0, 0xC3);


    // Disable call to CL_VoicePacket, as voice chat is not working becaused the Windows Mixer fix above
    patch_nop(0x0040e94e, 5);


    // Faster game start: the speed of the processor ("Measured CPU speed is %.2lf GHz") is measured for 10 ms instead
    // of 250 ms, before the splash screen is shown. The timer of Windows is exact enough for it (QueryPerformanceCounter).
    patch_int32(0x004643a9 + 1, 10);    // 004643a9  68fa000000  push 250 (Sleep in Sys_BenchmarkGHz)


    // Turn off "Run in safe mode?" dialog
    // Showed when game crashes (file __CoD2MP_s is found)
    patch_nop(0x004664cd, 2);           // 7506 (jne 0x4664d5)  ->  9090 (nop nop)
    patch_jump(0x004664d3, 0x4664fc);   // 7e27 (jle 0x4664fc)  ->  eb27 (jmp 0x4664fc)


    // No videos on game startup: "legal" (does not exist in the multiplayer) and, when com_introPlayed is 0 (first start of
    // the game, new player profile), atvi -> IW_logo -> cod_intro
    patch_nop(0x004349a8, 5);           // e803f6ffff call unskipable_cinematic (Com_Init)


    // Default of com_maxfps 250 instead of 85 (the default of competitive servers; the reset button of the options sets it)
    patch_int32(0x004340d1 + 1, 250);   // 004340d1  bf55000000  mov edi, 85 (Com_RegisterDvars)


    // Turn off "Set Optimal Settings?" and "Recommended Settings Update" dialog
    patch_nop(0x004345c3, 5);           // e818f9ffff call sub_433ee0
    patch_nop(0x0042d1a7, 5);           // e8346d0000 call sub_433ee0


    // Change text in console -> CoD2 MP: 1.3>
    patch_string_ptr(0x004064c6 + 1, "CoD2x MP");
    patch_string_ptr(0x004064c1 + 1, APP_VERSION);
    patch_string_ptr(0x004064cb + 1, "%s: %s> ");



    // How many cvars to show in console ("Too many to show" info message)
    patch_byte(0x004065fb + 2, 60); // originally 24
    // Number of chars of the cvar name to show
    patch_byte(0x00406091 + 1, 40); // originally 24, detailed dvar match
    patch_byte(0x00405c3c + 1, 40); // originally 24, cvar match
    // Number of chars of the cvar value to show, -1 = no limit (the renderer counts it down to 0)
    patch_byte(0x0040610d + 1, -1); // originally 40, detailed dvar match - current value
    patch_byte(0x0040617d + 1, -1); // originally 40, detailed dvar match - latched value
    patch_byte(0x0040624a + 1, -1); // originally 40, detailed dvar match - default value
    patch_byte(0x00405c8f + 1, -1); // originally 40, cvar match - current value
    // Dvar value X offset in console
    patch_float(0x005c41a0, 340.0f); // originally 200.0f



    // Fix console not closing when fatal error occured for server
    patch_byte(0x0046853b, 0xeb); // je => jmp  0x74 => 0xeb


    // Fix MG sensitivity
    patch_byte(0x0040867d, 0xeb); // 7416 je 0x408695 => EB16 jmp 0x408695



    // Fix crash when the memory of effects is full ("Out of effects memory!") and an effect is attached to an entity (muzzle flash).
    // The function that gets the shared record of the entity and its bone (00493d40) increased the reference count of a NULL record.
    // Now it returns the NULL record, the caller (00499f90) checks it and the effect is skipped.
    patch_byte(0x00493d72 + 1, 0x28); // 742d je 0x493da1 (xor eax, eax; inc [eax]) => 7428 je 0x493d9c (mov [edi], eax; return)



    // Allow scanning 32 LAN servers instead of 4
    patch_byte(0x00411bce + 2, 32); // 83fe04 -> 83fe20  -  originally 4 (28960 to 28963), now 32 (28960 to 28991)
    


    // Hot-reloading in debug mode
    #if DEBUG
        // DLL was hot-reloaded, we need to call the init functions again
        if (DLL_HOTRELOAD) {
            hook_hotreload_init = true;
        }

        // Watch for mss32.dll change
        hotreload_watch_dll();
    #endif

    logger_add("Patched CoD2MP_s.exe successfully.");

    return TRUE;
}