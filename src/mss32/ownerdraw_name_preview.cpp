/*
 * Preview of the player name in the options menu (ownerdraw 408): the name of the cvar of the item as the scoreboard
 * of a server shows it.
 *
 *       itemDef {
 *           ownerdraw   408
 *           dvar        "ui_name"      // the typed name
 *           rect        390 104 232 12
 *           textaligny  10             // the base line of the text in the rectangle
 *           textscale   .3
 *           forecolor   1 1 1 1
 *           visible     1
 *           decoration
 *       }
 *
 * A text item with the cvar is not enough, the scoreboard does not show the name as it is typed:
 *   - a text item reads a text starting with '@' as the name of a localized text ("@1ahoj" was shown as "1ahoj")
 *   - the userinfo can not have '\', ';' and '"' (Info_SetValueForKey removes them from the value)
 *   - a '%' is sent as the fullwidth percent sign, drawn as '%'; on an older server every '%' of a reliable command is
 *     a '.' (MSG_WriteReliableCommandToBuffer)
 *   - the server cleans the name (ClientCleanName): no leading spaces, at most 3 spaces in a row, 31 characters,
 *     "UnnamedPlayer" for an empty one; a CoD2x server also takes "&&1" out of it (player_name.cpp)
 * On a vanilla or older CoD2x server the name is cleaned by its rules and the renderer reads only the "^N" codes there;
 * the name is sent in the code page of the texts, so an emoji or a symbol is shown as the '?' the server gets.
 */

#include "ownerdraw_name_preview.h"

#include <limits.h>

#include "shared.h"
#include "chat.h"
#include "drawing.h"
#include "text.h"
#include "../shared/cod2_dvars.h"
#include "../shared/player_name.h"


#define NAME_PREVIEW_MAX_NAME   32      // MAX_NETNAME of the server, with the end of the text


/** The name as it gets to the server in the userinfo (a CoD2x server replaces the '%' itself, ClientCleanName). */
static void ownerdraw_name_preview_getSentName(const char* name, char* out, size_t size, bool cod2xRules)
{
    size_t length = 0;
    for (const char* p = name; *p && length < size - 1; p++) {
        if (*p == '\\' || *p == ';' || *p == '"')
            continue;
        out[length++] = (*p == '%' && !cod2xRules) ? '.' : *p;
    }
    out[length] = '\0';
}

/** Draws the name of the cvar of the item as the scoreboard shows it. */
void ownerdraw_name_preview_draw(const ownerDraw_t& draw)
{
    itemDef_t* item = draw.item;
    if (!item || !item->dvar || !item->dvar[0])
        return;

    bool cod2xRules = text_usesCoD2xCodes();
    char sent[256];
    ownerdraw_name_preview_getSentName(Dvar_GetString(item->dvar), sent, sizeof(sent), cod2xRules);

    // A vanilla / older server gets the name in the code page of the texts (Dvar_InfoString in chat.cpp): an emoji or a
    // symbol is a '?' there, a letter the code page does not have is the nearest one
    if (!cod2xRules)
        chat_userinfoToCodePage(sent);

    char name[NAME_PREVIEW_MAX_NAME];
    player_name_clean(sent, name, sizeof(name), cod2xRules);

    UI_DrawText(name, INT_MAX, UI_GetFontHandle(item->textFont, draw.scale), draw.x + draw.paddingX, draw.y + draw.paddingY,
        (horizontalAlign_e)draw.horzAlign, (verticalAlign_e)draw.vertAlign, draw.scale, (float*)draw.color, (textStyle_e)draw.textStyle);
}
