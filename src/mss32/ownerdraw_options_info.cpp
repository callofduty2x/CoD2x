/*
 * Information about the row under the cursor in the Options menu (ownerdraw 406, the right side of the frame
 * ui_mp/cod2x_options_frame.menu). The rows set three cvars when the cursor comes onto them (the macros of
 * ui_mp/cod2x_options.h):
 *
 *   ui_options_description      "@REFERENCE" of the description of the setting, "" for none
 *   ui_options_cvar      the cvar of the row as the menu has it ("cg_drawFPS", "ui_r_mode", "cg_hudChatPosition[0]"), "" for none
 *   ui_options_reason    "@REFERENCE" of the reason why a grayed out row does nothing now, "" for an enabled row
 *
 * The item shows them as a markdown text (ownerdraw_text_md.cpp): the description, the reason in yellow, how the change is
 * applied and the cvar it changes. A description can name the values of its list: "{REFERENCE}" is a localized string in
 * it, \n a new line. A ui_* cvar of the menu is a copy of a setting, the real one is shown:
 *   - the copies of the renderer and the sound settings (ui_r_mode, ui_snd_khz, ...) are set by Apply, which restarts
 *     the renderer or the sound
 *   - the language (ui_language, ui_textLanguage, ui_fontStyle) is set by Apply Language Change, the game restarts
 *   - the name (ui_name) and soft smoke (ui_zfeather) are set when the page is closed
 * Other cvars are applied at once, which is not written. (The only latched cvar of the options, m_rinput, is applied at
 * once by rinput.cpp.)
 */

#include "ownerdraw_options_info.h"

#include <map>
#include <math.h>
#include <string.h>
#include <string>

#include "shared.h"
#include "menu_dvar.h"
#include "ownerdraw_text_md.h"
#include "timer.h"
#include "../shared/cod2_dvars.h"


// How a change of the setting is applied
enum optionsInfoApply_e {
    OPTIONS_INFO_AT_ONCE,
    OPTIONS_INFO_RENDERER,      // Apply, vid_restart
    OPTIONS_INFO_SOUND,         // Apply, snd_restart
    OPTIONS_INFO_LANGUAGE,      // Apply Language Change, the game restarts
    OPTIONS_INFO_PAGE_CLOSE,    // when the page is closed
};

// The ui_* cvars of the menus that are not "ui_" + the name of the setting
static const struct {
    const char* menuName;
    const char* shownName;
    optionsInfoApply_e apply;
} ownerdraw_options_info_copies[] = {
    { "ui_language",        "loc_language",                     OPTIONS_INFO_LANGUAGE },
    { "ui_textLanguage",    "loc_textLanguage",                 OPTIONS_INFO_LANGUAGE },
    { "ui_fontStyle",       "cl_fontStyle",                     OPTIONS_INFO_LANGUAGE },
    { "ui_name",            "name",                             OPTIONS_INFO_PAGE_CLOSE },
    { "ui_zfeather",        "r_zFeather, r_depthPrepassModels", OPTIONS_INFO_PAGE_CLOSE },
    { "ui_mousePitch",      "m_pitch",                          OPTIONS_INFO_AT_ONCE },
};

static std::map<itemDef_t*, textMd_t> ownerdraw_options_info_views;    // the text of each item (its scroll position)


/**
 * The text of a "@REFERENCE" in the language of the game, other texts as they are. In the text, the two characters \n are a
 * new line and "{REFERENCE}" is a localized string: a description names the values of a list as the list shows them
 * ("- **{MENU_BILINEAR}**: the fastest").
 */
static std::string ownerdraw_options_info_localize(const char* text)
{
    std::string result = (text[0] == '@' && text[1]) ? UI_SafeTranslateString(text + 1) : text;
    for (size_t i = 0; (i = result.find("\\n", i)) != std::string::npos; i++)
        result.replace(i, 2, "\n");
    for (size_t open = 0; (open = result.find('{', open)) != std::string::npos; ) {
        size_t close = result.find('}', open);
        if (close == std::string::npos)
            break;
        std::string reference = result.substr(open + 1, close - open - 1);
        std::string value = UI_SafeTranslateString(reference.c_str());
        result.replace(open, close - open + 1, value);
        open += value.size();
    }
    return result;
}

/** The cvar shown for the name of the row and how its change is applied. */
static optionsInfoApply_e ownerdraw_options_info_getCvar(const char* menuName, std::string* shown)
{
    for (const auto& copy : ownerdraw_options_info_copies) {
        if (!strcmp(copy.menuName, menuName)) {
            *shown = copy.shownName;
            return copy.apply;
        }
    }

    // A copy "ui_<name>" of a setting set by Apply: the sound or the renderer is restarted
    if (!strncmp(menuName, "ui_", 3) && Dvar_GetDvarByName(menuName + 3)) {
        *shown = menuName + 3;
        bool sound = !strncmp(menuName + 3, "snd_", 4) || !strncmp(menuName + 3, "mss_", 4);
        return sound ? OPTIONS_INFO_SOUND : OPTIONS_INFO_RENDERER;
    }

    // A name of a slider ("cg_hudChatPosition[1]", "cg_chatTime/1000", "1-r_lodScale"): the cvar, with the number
    int index;
    dvar_t* dvar = menu_dvar_getCvar(menuName, &index);
    if (!dvar) {
        *shown = menuName;
        return OPTIONS_INFO_AT_ONCE;
    }
    *shown = dvar->name;
    if (index >= 0)
        *shown += "[" + std::to_string(index) + "]";
    return OPTIONS_INFO_AT_ONCE;
}

/**
 * For the rows of the timer of Windows (com_timerResolution, com_timerResolutionValue): the resolution used right now.
 * Windows rounds the requested one and a finer request (of the game, of another program) wins, so it is not always the
 * one of the row - then also the requested one, as a warning. Empty for the other rows.
 */
static std::string ownerdraw_options_info_getTimerText(const char* cvar)
{
    static const char prefix[] = "com_timerResolution";
    float requestedMs, currentMs;
    if (strncmp(cvar, prefix, sizeof(prefix) - 1) || !timer_getResolution(&requestedMs, &currentMs))
        return "";

    char value[32];
    snprintf(value, sizeof(value), " **%.3g ms**", currentMs);
    std::string text = ownerdraw_options_info_localize("@COD2X_TIMER_USED") + value;

    if (requestedMs > 0 && fabsf(currentMs - requestedMs) > 0.02f) {
        snprintf(value, sizeof(value), " **%.3g ms**. ", requestedMs);
        text += "\n\n^3" + ownerdraw_options_info_localize("@COD2X_TIMER_REQUESTED") + value +
            ownerdraw_options_info_localize("@COD2X_TIMER_DIFFERENT") + "^7";
    }
    return text;
}

/** The markdown text of the row under the cursor. */
static std::string ownerdraw_options_info_getText()
{
    std::string text = ownerdraw_options_info_localize(Dvar_GetString("ui_options_description"));

    const char* reason = Dvar_GetString("ui_options_reason");
    if (reason[0]) {
        if (!text.empty())
            text += "\n\n";
        text += "^3" + ownerdraw_options_info_localize(reason) + "^7";
    }

    const char* cvar = Dvar_GetString("ui_options_cvar");
    std::string timer = ownerdraw_options_info_getTimerText(cvar);
    if (!timer.empty()) {
        if (!text.empty())
            text += "\n\n";
        text += timer;
    }

    if (cvar[0]) {
        std::string shown;
        optionsInfoApply_e apply = ownerdraw_options_info_getCvar(cvar, &shown);
        // A change applied at once needs no words
        static const char* applyTexts[] = {
            NULL, "@COD2X_OPTIONS_APPLY_RENDERER", "@COD2X_OPTIONS_APPLY_SOUND", "@COD2X_OPTIONS_APPLY_LANGUAGE",
            "@COD2X_OPTIONS_APPLY_PAGE_CLOSE",
        };
        if (!text.empty())
            text += "\n\n";
        if (applyTexts[apply])
            text += "*" + ownerdraw_options_info_localize(applyTexts[apply]) + "*\n\n";
        text += ownerdraw_options_info_localize("@COD2X_OPTIONS_CVAR") + " `" + shown + "`";
    }
    return text;
}

/** Draws the information about the row under the cursor (ownerdraw 406). */
void ownerdraw_options_info_draw(const ownerDraw_t& draw)
{
    if (!draw.item)
        return;
    textMd_t* view = &ownerdraw_options_info_views[draw.item];
    ownerdraw_text_md_setText(view, ownerdraw_options_info_getText());
    ownerdraw_text_md_draw(view, draw);
}
