// CoD2x: macros of the Options menu (ui_mp/options_multi.menu and the files it includes). A page of options is written as a
// list of rows, one macro each:
//
//     OPTIONS_SECTION(options_controls_look, controls, "0")
//         OPTIONS_TABS_CONTROLS
//         OPTIONS_YESNO(0, "@MENU_FREE_LOOK", "cl_freelook", "@COD2X_DESCRIPTION_FREE_LOOK")
//         OPTIONS_SLIDER(15, "@MENU_MOUSE_SENSITIVITY", "sensitivity", 5, 1, 30, "")
//         OPTIONS_HEADING(30, "@MENU_MULTIPLAYER")
//         OPTIONS_BIND(52, "@MENU_CHAT", "chatmodepublic")
//     OPTIONS_SECTION_END
//
// Layout of the screen (640 x 480): the top bar has the title and the tabs (Game, Controls, Interface, Graphics, Audio), the
// frame menu options_multi draws them, the description of the row under the cursor and the preview on the right side of the
// separator (x 370). A section is a menu of its own (a menu holds at most 256 items) over the left side, from the buttons of
// the sections of its tab (y 70) to the bottom bar (Back, Apply). Only one section is open: a button closes all of
// them (OPTIONS_CLOSE_SECTIONS) and opens its own. The frame has to be outside of the rect of a section, else its tabs can not
// be clicked.
//
// Rows: the first argument is the y of the row, 0 is the first row (screen y 100). A row is 15 high, a heading 22 (it has a
// space above its text), so a page has room for about 20 rows. The texts are "@REFERENCE" localized strings or plain
// texts. While the cursor is over a row, the right side shows its description (a "@REFERENCE", "" for none), how a
// change is applied and the cvar (ownerdraw 406, ownerdraw_options_info.cpp).
// The macro arguments can not have commas, and a dvarStrList needs them: such a list is a #define, its name is the argument
// (#define GRAPHICS_LIST_RENDERER dvarStrList { "@MENU_AUTO", "none", "@MENU_DIRECTX_7", "dx7" }). A dvarFloatList has no
// commas.
//
//   OPTIONS_HEADING(y, text)
//       a heading of the rows under it, with a line
//   OPTIONS_YESNO(y, text, dvar, description)
//       Yes / No
//   OPTIONS_LIST(y, text, dvar, description, list)
//       a value of a list: dvarFloatList { ... } or dvarStrList { ... }
//   OPTIONS_ENUM(y, text, dvar, enumDvar, description)
//       a value of the list of an enum dvar (dvarEnumList, r_mode)
//   OPTIONS_SLIDER(y, text, dvar, default, min, max, description)
//       a slider with its value, a click on the value types an exact number
//   OPTIONS_COLOR(y, text, dvar, description)
//       a color box (ownerdraw 503), a click opens the color picker
//   OPTIONS_COLOR_DEFAULT_EX(y, text, dvar, description, color, extra)
//       a color box with the color shown while the cvar is empty
//   OPTIONS_XRAY_COLOR(y, text, dvar, description)
//       a color box of an x-ray color: "Team Color" next to it while the cvar is empty, else a button that empties it
//   OPTIONS_BIND(y, text, command)
//       a key of a command (OPTIONS_BIND_STATUS shows how to change it)
//   OPTIONS_BUTTON(y, text, description, script)
//       a button in the middle of the rows
//   OPTIONS_TEXT(y, text)
//       a line of text over the whole row
//
// _EX variants take one more argument, extra keywords of the items of the row (the label and the control): a condition
// ('dvarTest "ui_multiplayer" showDvar { "1" }') or an action that replaces the default one (OPTIONS_ACTION_APPLY).
// _DIM variants gray the row out while it does nothing: enabled only while the test dvar has one of the values (_DIM_NOT:
// disabled while it has one of them); reason is a "@REFERENCE" shown with the description why it does nothing. A yes / no
// or a list row hides its control and shows a gray copy of its value (the engine paints the value of a disabled control in
// its normal color), their last argument are extra keywords of the control (OPTIONS_ACTION_APPLY, or OPTIONS_NO_KEYWORDS); a
// slider and a color are drawn dimmed by the engine (OPTIONS_SLIDER_DIM, OPTIONS_COLOR_DIM, OPTIONS_COLOR2_DIM and the _NOT ones).
// A cvar of cgame is missing until the first match (it is only in the config): test it with _NOT ("disabled while it is
// off"), so a missing one leaves the row enabled. A reason can name the texts of the menu as {REFERENCE}:
//
//   OPTIONS_LIST_DIM_NOT(75, "@COD2X_TRANSPARENCY_AA", "r_aaAlpha", "@COD2X_DESCRIPTION_AA_ALPHA",
//       GRAPHICS_LIST_TRANSPARENCY_AA, "ui_r_aasamples", "1", "@COD2X_REASON_NEEDS_AA", OPTIONS_NO_KEYWORDS)
//
// A row of a cvar (yes / no, list, slider, color) has a reset button in front of its value (OPTIONS_RESET_BUTTON, ownerdraw
// 505): shown while the cvar is not its default, a click sets the default. ui_* cvars have none (the copies of the
// settings set by Apply, the language).
// Bottom bar of a section: OPTIONS_APPLY(script) is shown after a change of a row with OPTIONS_ACTION_APPLY (ui_options_apply 1).
//
// Rules of the macros of the menu files (the preprocessor of the game drops the rest of the file; only some errors are
// printed, "^1Error: file ..., line ...: ..."):
//   - no empty macro and no empty argument: "nothing" is OPTIONS_NO_KEYWORDS, a keyword the items already have
//   - no "#" operator (a string of an argument): a name that is needed as a string is an argument of its own
//   - no macro with arguments inside the argument of another macro ("define ... missing parms"): write it out; a macro
//     without arguments is fine (OPTIONS_ACTION_APPLY)
//   - a macro is defined before the macros that use it
//   - extra keywords can replace the action of a row (the last one is used), not its mouseEnter (the first one is used)
//   - "rect x y w h 0 0": a macro is one line, and rect reads its two alignment numbers from its line - without them it
//     takes the keyword after it and its value

// Extra keywords of an item when it has none (the items are visible anyway)
#define OPTIONS_NO_KEYWORDS visible 1

// -------------------------------------------------------------------------------------------------------------------------
// Layout
// -------------------------------------------------------------------------------------------------------------------------

#define OPTIONS_SECTION_RECT        0 66 368 382 0 0 // screen 0 66 - 368 448: under the top bar, left of the separator
#define OPTIONS_ROWS_ORIGIN         50 34           // relative to the section: screen 50 100
#define OPTIONS_SLIDER_OFFSET       0 -2            // a slider is drawn lower than the texts: 2 up (origin adds to the rect)
#define OPTIONS_SLIDER_X            170             // the item of a slider: its bar, where the values of the rows start
#define OPTIONS_SLIDER_WIDTH        110
#define OPTIONS_COLOR_ORIGIN        50 35           // a color box in the middle of its row
#define OPTIONS_HEADING_LINE_ORIGIN 50 52           // the line of a heading, 18 under the y of its row
#define OPTIONS_TABS_ORIGIN         40 4            // buttons of the sections: screen 40 70
#define OPTIONS_PANEL_X             382             // the right side (preview, information): from the separator (x 370)
#define OPTIONS_PANEL_WIDTH         248             // to 10 units from the edge of the screen
#define OPTIONS_BOTTOM_ORIGIN       40 356          // Back, Apply: screen 40 422
#define OPTIONS_RESET_ORIGIN        50 35           // the reset button of a row, in the middle of its row

// Text sizes: 10 % smaller than the options of the game
#define OPTIONS_TEXT_SCALE          .225            // the rows
#define OPTIONS_HEADING_SCALE       .21
#define OPTIONS_NOTE_SCALE          .2              // a line of text (OPTIONS_TEXT), how to change a key
#define OPTIONS_SECTION_SCALE       .22             // the buttons of the sections
#define OPTIONS_BUTTON_SCALE        .24             // a button in the rows
#define OPTIONS_BOTTOM_SCALE        .315            // Back, Apply

#define OPTIONS_DISABLED_COLOR      .5 .5 .5 1
#define OPTIONS_HEADING_COLOR       .93 .76 .31 1
#define OPTIONS_HEADING_LINE_COLOR  .93 .76 .31 .45
#define OPTIONS_TAB_COLOR           .9 .9 .9 1
#define OPTIONS_TAB_ACTIVE_COLOR    UI_FOCUS_COLOR
#define OPTIONS_TAB_BACKCOLOR       0 0 0 .35
#define OPTIONS_TAB_ACTIVE_BACKCOLOR .35 .27 .08 .55
#define OPTIONS_TAB_BORDERCOLOR     .6 .6 .6 .35

// Every section menu of the Options menu, closed before another one is opened
#define OPTIONS_CLOSE_SECTIONS \
	close options_game_general; close options_game_name; close options_game_config; \
	close options_controls_look; close options_controls_move; close options_controls_shoot; close options_controls_interact; \
	close options_controls_custom; \
	close options_interface_hud; close options_interface_layout; close options_interface_colors; close options_interface_teammates; \
	close options_interface_teammates_match; close options_interface_teammates_settings; close options_interface_teammates_spectator; \
	close options_interface_teammates_demo; \
	close options_graphics_display; close options_graphics_filmtweaks; close options_graphics_quality; close options_graphics_textures; \
	close options_graphics_performance; \
	close options_audio;

// -------------------------------------------------------------------------------------------------------------------------
// Sections
// -------------------------------------------------------------------------------------------------------------------------

// A section: the menu, its name and tab are kept in ui_options_section / ui_options_tab (the lit buttons), preview: "0" none,
// "1" HUD, "2" console, "4" / "5" players seen while alive / while dead or spectating. OPTIONS_SECTION_EX also runs the script open when the section is opened, OPTIONS_SECTION_EX2 also the
// script close when it is closed. The menu has Back; it ends with OPTIONS_SECTION_END.
#define OPTIONS_SECTION_OPEN(pName, pTab, pPreview) \
	setdvar ui_options_tab pTab; setdvar ui_options_section pName; setdvar ui_options_preview pPreview; \
	setdvar ui_options_description ""; setdvar ui_options_cvar ""; setdvar ui_options_reason "";

// Show Game, in a match: the toggle of the game behind the Options - the background picture, its darkening and the preview
// of the section are hidden (ui_showGame, menu_background.cpp). ui_options_showGame: 1 = Show Game, 2 = Show Background.
#define OPTIONS_SHOW_GAME_BUTTON(pText, pState, pScript) \
	itemDef \
		{ \
			name options_showgame \
			text pText \
			type ITEM_TYPE_BUTTON \
			style WINDOW_STYLE_EMPTY \
			textstyle UI_BUTTON_TEXT_STYLE \
			rect 188 0 140 20 0 0 \
			origin OPTIONS_BOTTOM_ORIGIN \
			textalign ITEM_ALIGN_RIGHT \
			textscale OPTIONS_BOTTOM_SCALE \
			textalignx 140 \
			textaligny 16 \
			forecolor .9 .9 .9 1 \
			visible 1 \
			textfont UI_FONT_NORMAL \
			dvarTest "ui_options_showGame" \
			showDvar { pState } \
			mouseEnter { play "mouse_over"; setdvar ui_options_description "@COD2X_DESCRIPTION_SHOW_GAME"; setdvar ui_options_cvar ""; setdvar ui_options_reason ""; } \
			action { play "mouse_click"; pScript } \
		}

#define OPTIONS_SECTION_BACK \
	onESC { close options_multi; } \
	itemDef \
		{ \
			name options_back \
			text "@MENU_BACK" \
			type ITEM_TYPE_BUTTON \
			style WINDOW_STYLE_EMPTY \
			textstyle UI_BUTTON_TEXT_STYLE \
			rect 0 0 80 20 0 0 \
			origin OPTIONS_BOTTOM_ORIGIN \
			textalign ITEM_ALIGN_LEFT \
			textscale OPTIONS_BOTTOM_SCALE \
			textalignx 0 \
			textaligny 16 \
			forecolor .9 .9 .9 1 \
			visible 1 \
			textfont UI_FONT_NORMAL \
			mouseEnter { play "mouse_over"; } \
			action { play "mouse_click"; close options_multi; } \
		} \
	OPTIONS_SHOW_GAME_BUTTON("@COD2X_SHOW_GAME", "1", setdvar ui_showGame "1"; setdvar ui_background_dim "0";) \
	OPTIONS_SHOW_GAME_BUTTON("@COD2X_SHOW_BACKGROUND", "2", setdvar ui_showGame "0"; setdvar ui_background_dim "1";)

#define OPTIONS_SECTION_HEAD(pName) \
	menuDef \
	{ \
		name pName \
		fullScreen 0 \
		rect OPTIONS_SECTION_RECT \
		focusColor GLOBAL_FOCUSED_COLOR \
		disablecolor OPTIONS_DISABLED_COLOR \
		soundloop ""

#define OPTIONS_SECTION(pName, pTab, pPreview) \
	OPTIONS_SECTION_HEAD(pName) \
		onOpen { OPTIONS_SECTION_OPEN(pName, pTab, pPreview) } \
		OPTIONS_SECTION_BACK

#define OPTIONS_SECTION_EX(pName, pTab, pPreview, pOpen) \
	OPTIONS_SECTION_HEAD(pName) \
		onOpen { OPTIONS_SECTION_OPEN(pName, pTab, pPreview) pOpen } \
		OPTIONS_SECTION_BACK

#define OPTIONS_SECTION_EX2(pName, pTab, pPreview, pOpen, pClose) \
	OPTIONS_SECTION_HEAD(pName) \
		onOpen { OPTIONS_SECTION_OPEN(pName, pTab, pPreview) pOpen } \
		onClose { pClose } \
		OPTIONS_SECTION_BACK

#define OPTIONS_SECTION_END }

// A button that opens a section, pY 0 is the bar under the top bar. pCenter is the half of the width (the center of the text),
// pHover the script while the cursor is on it, pExtra extra keywords.
#define OPTIONS_SECTION_LINK(pX, pY, pWidth, pCenter, pText, pName, pHover, pExtra) \
	itemDef \
	{ \
		name options_section_button \
		type ITEM_TYPE_BUTTON \
		text pText \
		rect pX pY pWidth 16 0 0 \
		origin OPTIONS_TABS_ORIGIN \
		textstyle OPTIONS_ITEM_TEXT_STYLE \
		textalign ITEM_ALIGN_CENTER \
		textalignx pCenter \
		textaligny 12 \
		textscale OPTIONS_SECTION_SCALE \
		style WINDOW_STYLE_FILLED \
		border 1 \
		bordersize 1 \
		bordercolor OPTIONS_TAB_BORDERCOLOR \
		backcolor OPTIONS_TAB_BACKCOLOR \
		forecolor OPTIONS_TAB_COLOR \
		visible 1 \
		mouseEnter { pHover } \
		action { play "mouse_click"; OPTIONS_CLOSE_SECTIONS open pName; } \
		pExtra \
	}

// The lit copy of the button over it, while one of the sections is open: pNames are their names as strings
#define OPTIONS_SECTION_LIT(pX, pY, pWidth, pCenter, pText, pNames) \
	itemDef \
	{ \
		name options_section_button_active \
		text pText \
		rect pX pY pWidth 16 0 0 \
		origin OPTIONS_TABS_ORIGIN \
		textstyle OPTIONS_ITEM_TEXT_STYLE \
		textalign ITEM_ALIGN_CENTER \
		textalignx pCenter \
		textaligny 12 \
		textscale OPTIONS_SECTION_SCALE \
		style WINDOW_STYLE_FILLED \
		border 1 \
		bordersize 1 \
		bordercolor OPTIONS_TAB_BORDERCOLOR \
		backcolor OPTIONS_TAB_ACTIVE_BACKCOLOR \
		forecolor OPTIONS_TAB_ACTIVE_COLOR \
		visible 1 \
		dvarTest "ui_options_section" \
		showDvar { pNames } \
		decoration \
	}

// A button of a section in the bar under the top bar, with its lit copy while the section is open. The name is given twice,
// as a name and as a string (no "#" operator).
#define OPTIONS_SECTION_BUTTON(pX, pWidth, pCenter, pText, pName, pNameString) \
	OPTIONS_SECTION_LINK(pX, 0, pWidth, pCenter, pText, pName, play "mouse_over";, OPTIONS_NO_KEYWORDS) \
	OPTIONS_SECTION_LIT(pX, 0, pWidth, pCenter, pText, pNameString)

// The section buttons of each tab, in every section of the tab
#define OPTIONS_TABS_GAME \
	OPTIONS_SECTION_BUTTON(0, 80, 40, "@COD2X_GENERAL", options_game_general, "options_game_general") \
	OPTIONS_SECTION_BUTTON(84, 80, 40, "@MENU_PLAYER_NAME", options_game_name, "options_game_name") \
	OPTIONS_SECTION_BUTTON(168, 80, 40, "Config", options_game_config, "options_game_config")

// The widths are from the longest texts: Look in Polish, Move and Interact in Russian
#define OPTIONS_TABS_CONTROLS \
	OPTIONS_SECTION_BUTTON(0, 64, 32, "@MENU_LOOK", options_controls_look, "options_controls_look") \
	OPTIONS_SECTION_BUTTON(67, 66, 33, "@MENU_MOVE", options_controls_move, "options_controls_move") \
	OPTIONS_SECTION_BUTTON(136, 54, 27, "@MENU_SHOOT", options_controls_shoot, "options_controls_shoot") \
	OPTIONS_SECTION_BUTTON(193, 74, 37, "@MENU_INTERACT", options_controls_interact, "options_controls_interact") \
	OPTIONS_SECTION_BUTTON(270, 48, 24, "@COD2X_BINDS_TAB", options_controls_custom, "options_controls_custom")

// X-ray has five pages (general, match, public, spectator, demo - cod2x_options_interface.menu): the button opens the one
// whose settings are used now (ui_xrayUsed, xray.cpp), In Public when none is (the main menu)
#define OPTIONS_TABS_INTERFACE \
	OPTIONS_SECTION_BUTTON(0, 70, 35, "HUD", options_interface_hud, "options_interface_hud") \
	OPTIONS_SECTION_BUTTON(74, 70, 35, "@COD2X_LAYOUT", options_interface_layout, "options_interface_layout") \
	OPTIONS_SECTION_BUTTON(148, 70, 35, "@COD2X_COLORS", options_interface_colors, "options_interface_colors") \
	OPTIONS_SECTION_LINK(222, 0, 70, 35, "@COD2X_XRAY", options_interface_teammates, play "mouse_over";, dvarTest "ui_xrayUsed" showDvar { "public"; "none" }) \
	OPTIONS_SECTION_LINK(222, 0, 70, 35, "@COD2X_XRAY", options_interface_teammates_match, play "mouse_over";, dvarTest "ui_xrayUsed" showDvar { "match" }) \
	OPTIONS_SECTION_LINK(222, 0, 70, 35, "@COD2X_XRAY", options_interface_teammates_spectator, play "mouse_over";, dvarTest "ui_xrayUsed" showDvar { "spectator" }) \
	OPTIONS_SECTION_LINK(222, 0, 70, 35, "@COD2X_XRAY", options_interface_teammates_demo, play "mouse_over";, dvarTest "ui_xrayUsed" showDvar { "demo" }) \
	OPTIONS_SECTION_LIT(222, 0, 70, 35, "@COD2X_XRAY", "options_interface_teammates"; "options_interface_teammates_match"; "options_interface_teammates_settings"; "options_interface_teammates_spectator"; "options_interface_teammates_demo")

#define OPTIONS_TABS_GRAPHICS \
	OPTIONS_SECTION_BUTTON(0, 60, 30, "@COD2X_DISPLAY", options_graphics_display, "options_graphics_display") \
	OPTIONS_SECTION_BUTTON(63, 60, 30, "Filmtweaks", options_graphics_filmtweaks, "options_graphics_filmtweaks") \
	OPTIONS_SECTION_BUTTON(126, 60, 30, "@MENU_QUALITY", options_graphics_quality, "options_graphics_quality") \
	OPTIONS_SECTION_BUTTON(189, 60, 30, "@COD2X_TEXTURES", options_graphics_textures, "options_graphics_textures") \
	OPTIONS_SECTION_BUTTON(252, 66, 33, "@MENU_PERFORMANCE", options_graphics_performance, "options_graphics_performance")

// -------------------------------------------------------------------------------------------------------------------------
// Bottom bar of a section
// -------------------------------------------------------------------------------------------------------------------------

#define OPTIONS_BOTTOM_BUTTON(pName, pX, pText, pAction, pExtra) \
	itemDef \
	{ \
		name pName \
		text pText \
		type ITEM_TYPE_BUTTON \
		style WINDOW_STYLE_EMPTY \
		textstyle UI_BUTTON_TEXT_STYLE \
		rect pX 0 90 20 0 0 \
		origin OPTIONS_BOTTOM_ORIGIN \
		textalign ITEM_ALIGN_LEFT \
		textscale OPTIONS_BOTTOM_SCALE \
		textalignx 0 \
		textaligny 16 \
		forecolor .9 .9 .9 1 \
		visible 1 \
		textfont UI_FONT_NORMAL \
		mouseEnter { play "mouse_over"; } \
		action { play "mouse_click"; pAction } \
		pExtra \
	}

// Apply, shown after a change of a row with OPTIONS_ACTION_APPLY
#define OPTIONS_APPLY(pScript) \
	OPTIONS_BOTTOM_BUTTON(options_apply, 160, "@MENU_APPLY", pScript, dvarTest "ui_options_apply" showDvar { "1" })

// The action of a control whose change is applied by Apply
#define OPTIONS_ACTION_APPLY action { play "mouse_click"; setdvar ui_options_apply "1"; }

// -------------------------------------------------------------------------------------------------------------------------
// Rows
// -------------------------------------------------------------------------------------------------------------------------

#define OPTIONS_ROW_STYLE \
	origin OPTIONS_ROWS_ORIGIN \
	textstyle OPTIONS_ITEM_TEXT_STYLE \
	textalign OPTIONS_ITEM_ALIGN \
	textaligny OPTIONS_ITEM_ALIGN_Y \
	textscale OPTIONS_TEXT_SCALE \
	style WINDOW_STYLE_FILLED \
	backcolor OPTIONS_CONTROL_BACKCOLOR \
	forecolor OPTIONS_CONTROL_FORECOLOR \
	visible 1

// The cursor came onto a row: the right side shows the description, the cvar and why the row is grayed out (ownerdraw 406,
// ownerdraw_options_info.cpp). pName is the cvar of the row as the menu has it ("" for none), pReason "" for an enabled row.
#define OPTIONS_HOVER_SCRIPT(pDescription, pName, pReason) \
	play "mouse_over"; setdvar ui_options_description pDescription; setdvar ui_options_cvar pName; setdvar ui_options_reason pReason;

// The text of a row on its left side
#define OPTIONS_LABEL(pY, pText, pExtra) \
	itemDef \
	{ \
		name options_label \
		type ITEM_TYPE_BUTTON \
		text pText \
		rect 0 pY 1 13 0 0 \
		OPTIONS_ROW_STYLE \
		textalignx OPTIONS_ITEM_ALIGN_X \
		pExtra \
		decoration \
	}

// The control of a row: over the whole row (the cursor anywhere on the row), its value on the right side
#define OPTIONS_CONTROL(pY, pType, pName, pDvar, pDescription, pExtra) \
	itemDef \
	{ \
		name options_control \
		type pType \
		text " " \
		pDvar \
		rect 0 pY OPTIONS_BIND_SIZE 0 0 \
		OPTIONS_ROW_STYLE \
		textalignx OPTIONS_BIND_ALIGN_X \
		mouseEnter { OPTIONS_HOVER_SCRIPT(pDescription, pName, "") } \
		action { play "mouse_click"; } \
		pExtra \
	}

// The value of a disabled control in gray, a decoration in its place
#define OPTIONS_GRAY(pY, pType, pDvar, pExtra) \
	itemDef \
	{ \
		name options_gray \
		type pType \
		text " " \
		pDvar \
		rect 0 pY OPTIONS_BIND_SIZE 0 0 \
		OPTIONS_ROW_STYLE \
		textalignx OPTIONS_BIND_ALIGN_X \
		forecolor OPTIONS_DISABLED_COLOR \
		pExtra \
		decoration \
	}

// A grayed out row takes no mouse: this empty item over it, shown only while the row is disabled (pCondition), shows the
// description and why the row does nothing (pReason)
#define OPTIONS_DISABLED_HOVER(pY, pName, pDescription, pReason, pCondition) \
	itemDef \
	{ \
		name options_disabled_hover \
		type ITEM_TYPE_BUTTON \
		rect 0 pY OPTIONS_BIND_SIZE 0 0 \
		origin OPTIONS_ROWS_ORIGIN \
		visible 1 \
		pCondition \
		mouseEnter { OPTIONS_HOVER_SCRIPT(pDescription, pName, pReason) } \
	}

// The reset button of a row in front of its value (ownerdraw 505, ownerdraw_reset.cpp): shown while the cvar is not its
// default, a click sets the default; none for a ui_* cvar. pName is the cvar of the row (also "name[1]", "1-name").
// _AT: at pX, for a row with more values (15 in front of the value).
#define OPTIONS_RESET_BUTTON_AT(pX, pY, pName, pExtra) \
	itemDef \
	{ \
		name options_reset \
		ownerdraw 505 \
		dvar pName \
		rect pX pY 10 10 0 0 \
		origin OPTIONS_RESET_ORIGIN \
		visible 1 \
		pExtra \
		decoration \
	}
#define OPTIONS_RESET_BUTTON(pY, pName, pExtra) \
	OPTIONS_RESET_BUTTON_AT(165, pY, pName, pExtra)

#define OPTIONS_HEADING(pY, pText) \
	itemDef \
	{ \
		name options_heading \
		type ITEM_TYPE_TEXT \
		text pText \
		rect 0 pY 300 15 0 0 \
		origin OPTIONS_ROWS_ORIGIN \
		textstyle OPTIONS_ITEM_TEXT_STYLE \
		textalign ITEM_ALIGN_LEFT \
		textalignx 0 \
		textaligny 16 \
		textscale OPTIONS_HEADING_SCALE \
		forecolor OPTIONS_HEADING_COLOR \
		visible 1 \
		decoration \
	} \
	itemDef \
	{ \
		name options_heading_line \
		rect 0 pY 300 1 0 0 \
		origin OPTIONS_HEADING_LINE_ORIGIN \
		style WINDOW_STYLE_FILLED \
		backcolor OPTIONS_HEADING_LINE_COLOR \
		visible 1 \
		decoration \
	}

#define OPTIONS_TEXT(pY, pText) \
	itemDef \
	{ \
		name options_text \
		type ITEM_TYPE_TEXT \
		text pText \
		rect 0 pY 300 13 0 0 \
		OPTIONS_ROW_STYLE \
		textalignx 0 \
		textscale OPTIONS_NOTE_SCALE \
		forecolor .75 .75 .75 1 \
		decoration \
	}

// A row that is grayed out: enabled while pTest has one of pValues (_NOT: disabled while it has one of them). The control
// is hidden and its gray copy shown in its place; the cursor over the gray row shows pReason.
#define OPTIONS_DIM_ROW(pY, pText, pType, pName, pDvar, pDescription, pTest, pValues, pReason, pExtra) \
	OPTIONS_LABEL(pY, pText, dvarTest pTest enableDvar { pValues }) \
	OPTIONS_RESET_BUTTON(pY, pName, dvarTest pTest enableDvar { pValues }) \
	OPTIONS_CONTROL(pY, pType, pName, pDvar, pDescription, dvarTest pTest showDvar { pValues } pExtra) \
	OPTIONS_GRAY(pY, pType, pDvar, dvarTest pTest hideDvar { pValues }) \
	OPTIONS_DISABLED_HOVER(pY, pName, pDescription, pReason, dvarTest pTest hideDvar { pValues })
#define OPTIONS_DIM_NOT_ROW(pY, pText, pType, pName, pDvar, pDescription, pTest, pValues, pReason, pExtra) \
	OPTIONS_LABEL(pY, pText, dvarTest pTest disableDvar { pValues }) \
	OPTIONS_RESET_BUTTON(pY, pName, dvarTest pTest disableDvar { pValues }) \
	OPTIONS_CONTROL(pY, pType, pName, pDvar, pDescription, dvarTest pTest hideDvar { pValues } pExtra) \
	OPTIONS_GRAY(pY, pType, pDvar, dvarTest pTest showDvar { pValues }) \
	OPTIONS_DISABLED_HOVER(pY, pName, pDescription, pReason, dvarTest pTest showDvar { pValues })

#define OPTIONS_YESNO_EX(pY, pText, pDvar, pDescription, pExtra) \
	OPTIONS_LABEL(pY, pText, pExtra) \
	OPTIONS_RESET_BUTTON(pY, pDvar, pExtra) \
	OPTIONS_CONTROL(pY, ITEM_TYPE_YESNO, pDvar, dvar pDvar, pDescription, pExtra)
#define OPTIONS_YESNO(pY, pText, pDvar, pDescription) \
	OPTIONS_YESNO_EX(pY, pText, pDvar, pDescription, OPTIONS_NO_KEYWORDS)
#define OPTIONS_YESNO_DIM(pY, pText, pDvar, pDescription, pTest, pValues, pReason, pExtra) \
	OPTIONS_DIM_ROW(pY, pText, ITEM_TYPE_YESNO, pDvar, dvar pDvar, pDescription, pTest, pValues, pReason, pExtra)
#define OPTIONS_YESNO_DIM_NOT(pY, pText, pDvar, pDescription, pTest, pValues, pReason, pExtra) \
	OPTIONS_DIM_NOT_ROW(pY, pText, ITEM_TYPE_YESNO, pDvar, dvar pDvar, pDescription, pTest, pValues, pReason, pExtra)

#define OPTIONS_LIST_EX(pY, pText, pDvar, pDescription, pList, pExtra) \
	OPTIONS_LABEL(pY, pText, pExtra) \
	OPTIONS_RESET_BUTTON(pY, pDvar, pExtra) \
	OPTIONS_CONTROL(pY, ITEM_TYPE_MULTI, pDvar, dvar pDvar pList, pDescription, pExtra)
#define OPTIONS_LIST(pY, pText, pDvar, pDescription, pList) \
	OPTIONS_LIST_EX(pY, pText, pDvar, pDescription, pList, OPTIONS_NO_KEYWORDS)
#define OPTIONS_LIST_DIM(pY, pText, pDvar, pDescription, pList, pTest, pValues, pReason, pExtra) \
	OPTIONS_DIM_ROW(pY, pText, ITEM_TYPE_MULTI, pDvar, dvar pDvar pList, pDescription, pTest, pValues, pReason, pExtra)
#define OPTIONS_LIST_DIM_NOT(pY, pText, pDvar, pDescription, pList, pTest, pValues, pReason, pExtra) \
	OPTIONS_DIM_NOT_ROW(pY, pText, ITEM_TYPE_MULTI, pDvar, dvar pDvar pList, pDescription, pTest, pValues, pReason, pExtra)

#define OPTIONS_ENUM_EX(pY, pText, pDvar, pEnumDvar, pDescription, pExtra) \
	OPTIONS_LABEL(pY, pText, pExtra) \
	OPTIONS_CONTROL(pY, ITEM_TYPE_DVARENUM, pDvar, dvar pDvar dvarEnumList pEnumDvar, pDescription, pExtra)
#define OPTIONS_ENUM(pY, pText, pDvar, pEnumDvar, pDescription) \
	OPTIONS_ENUM_EX(pY, pText, pDvar, pEnumDvar, pDescription, OPTIONS_NO_KEYWORDS)
#define OPTIONS_ENUM_DIM_NOT(pY, pText, pDvar, pEnumDvar, pDescription, pTest, pValues, pReason, pExtra) \
	OPTIONS_DIM_NOT_ROW(pY, pText, ITEM_TYPE_DVARENUM, pDvar, dvar pDvar dvarEnumList pEnumDvar, pDescription, pTest, pValues, pReason, pExtra)

// A part of a row from its left side, pWidth wide, for a control that does not cover the row: an empty item that shows the
// description and takes no click
#define OPTIONS_ROW_HOVER(pY, pWidth, pName, pDescription, pExtra) \
	itemDef \
	{ \
		name options_label_hover \
		type ITEM_TYPE_BUTTON \
		rect 0 pY pWidth 13 0 0 \
		origin OPTIONS_ROWS_ORIGIN \
		visible 1 \
		mouseEnter { OPTIONS_HOVER_SCRIPT(pDescription, pName, "") } \
		pExtra \
	}
// The label of a row (a slider has its own item over the bar)
#define OPTIONS_LABEL_HOVER(pY, pName, pDescription, pExtra) \
	OPTIONS_ROW_HOVER(pY, 170, pName, pDescription, pExtra)
// The whole row of a color: the boxes are decorations (they take their clicks in Menu_HandleKey, before the items), so the
// cursor on a box is on its row too - the description, and ui_options_cvar for the previews (the x-ray color of the team)
#define OPTIONS_COLOR_HOVER(pY, pName, pDescription, pExtra) \
	OPTIONS_ROW_HOVER(pY, 345, pName, pDescription, pExtra)

// A slider: its item covers only the bar - the engine sets the value from the place of a click anywhere in the item, a
// click on the label or next to the bar would change it. The value next to it can be typed: a click on it edits the number
// (editfield_number.cpp, by the name options_slider_value), also out of pMin - pMax when the cvar allows it.
#define OPTIONS_SLIDER_EX(pY, pText, pDvar, pDefault, pMin, pMax, pDescription, pExtra) \
	OPTIONS_LABEL(pY, pText, pExtra) \
	OPTIONS_LABEL_HOVER(pY, pDvar, pDescription, pExtra) \
	OPTIONS_RESET_BUTTON(pY, pDvar, pExtra) \
	itemDef \
	{ \
		name options_slider \
		type ITEM_TYPE_SLIDER \
		text " " \
		dvarfloat pDvar pDefault pMin pMax \
		rect OPTIONS_SLIDER_X pY OPTIONS_SLIDER_WIDTH 13 0 0 \
		OPTIONS_ROW_STYLE \
		origin OPTIONS_SLIDER_OFFSET \
		textalignx 0 \
		mouseEnter { OPTIONS_HOVER_SCRIPT(pDescription, pDvar, "") } \
		action { play "mouse_click"; } \
		pExtra \
	} \
	itemDef \
	{ \
		name options_slider_value \
		text "" \
		type ITEM_TYPE_DECIMALFIELD \
		dvarfloat pDvar pDefault pMin pMax \
		rect 280 pY 65 12 0 0 \
		OPTIONS_ROW_STYLE \
		textalign ITEM_ALIGN_RIGHT \
		textalignx 0 \
		mouseEnter { OPTIONS_HOVER_SCRIPT(pDescription, pDvar, "") } \
		pExtra \
	}
#define OPTIONS_SLIDER(pY, pText, pDvar, pDefault, pMin, pMax, pDescription) \
	OPTIONS_SLIDER_EX(pY, pText, pDvar, pDefault, pMin, pMax, pDescription, OPTIONS_NO_KEYWORDS)
// A slider disabled while pTest does not have one of pValues: the engine draws it dimmed
#define OPTIONS_SLIDER_DIM(pY, pText, pDvar, pDefault, pMin, pMax, pDescription, pTest, pValues, pReason) \
	OPTIONS_SLIDER_EX(pY, pText, pDvar, pDefault, pMin, pMax, pDescription, dvarTest pTest enableDvar { pValues }) \
	OPTIONS_DISABLED_HOVER(pY, pDvar, pDescription, pReason, dvarTest pTest hideDvar { pValues })
// A slider disabled while pTest has one of pValues
#define OPTIONS_SLIDER_DIM_NOT(pY, pText, pDvar, pDefault, pMin, pMax, pDescription, pTest, pValues, pReason) \
	OPTIONS_SLIDER_EX(pY, pText, pDvar, pDefault, pMin, pMax, pDescription, dvarTest pTest disableDvar { pValues }) \
	OPTIONS_DISABLED_HOVER(pY, pDvar, pDescription, pReason, dvarTest pTest showDvar { pValues })

// A color box: the label is a decoration, OPTIONS_COLOR_HOVER over the row shows the description (the box takes its own clicks)
#define OPTIONS_COLOR_BOX(pX, pY, pDvar, pExtra) \
	itemDef \
	{ \
		name options_color_box \
		ownerdraw 503 \
		dvar pDvar \
		rect pX pY 50 11 0 0 \
		origin OPTIONS_COLOR_ORIGIN \
		forecolor 1 1 1 1 \
		visible 1 \
		pExtra \
		decoration \
	}
// The box shows pColor ("r g b a") while the cvar is empty (it is set by the game or the server then)
#define OPTIONS_COLOR_DEFAULT_EX(pY, pText, pDvar, pDescription, pColor, pExtra) \
	OPTIONS_LABEL(pY, pText, pExtra) \
	OPTIONS_RESET_BUTTON(pY, pDvar, pExtra) \
	OPTIONS_COLOR_HOVER(pY, pDvar, pDescription, pExtra) \
	OPTIONS_COLOR_BOX(180, pY, pDvar, forecolor pColor pExtra)
#define OPTIONS_COLOR_EX(pY, pText, pDvar, pDescription, pExtra) \
	OPTIONS_COLOR_DEFAULT_EX(pY, pText, pDvar, pDescription, 1 1 1 1, pExtra)
#define OPTIONS_COLOR(pY, pText, pDvar, pDescription) \
	OPTIONS_COLOR_EX(pY, pText, pDvar, pDescription, OPTIONS_NO_KEYWORDS)
// A color disabled while pTest does not have one of pValues (the box is dimmed)
#define OPTIONS_COLOR_DIM(pY, pText, pDvar, pDescription, pColor, pTest, pValues, pReason) \
	OPTIONS_COLOR_DEFAULT_EX(pY, pText, pDvar, pDescription, pColor, dvarTest pTest enableDvar { pValues }) \
	OPTIONS_DISABLED_HOVER(pY, pDvar, pDescription, pReason, dvarTest pTest hideDvar { pValues })
// A color disabled while pTest has one of pValues
#define OPTIONS_COLOR_DIM_NOT(pY, pText, pDvar, pDescription, pColor, pTest, pValues, pReason) \
	OPTIONS_COLOR_DEFAULT_EX(pY, pText, pDvar, pDescription, pColor, dvarTest pTest disableDvar { pValues }) \
	OPTIONS_DISABLED_HOVER(pY, pDvar, pDescription, pReason, dvarTest pTest showDvar { pValues })
// An x-ray color, empty = the color of the team: the box shows the real color of the team then, with the text "Team Color"; while
// it is set, the reset button (ownerdraw 505) is a button "Use Team Color" in the place of the text, not the arrow. Both are
// parts of the ownerdraw items. The button ends where the lines of the headings end (300); a longer text of a language is
// drawn smaller.
#define OPTIONS_XRAY_COLOR(pY, pText, pDvar, pDescription) \
	OPTIONS_LABEL(pY, pText, OPTIONS_NO_KEYWORDS) \
	OPTIONS_COLOR_HOVER(pY, pDvar, pDescription, OPTIONS_NO_KEYWORDS) \
	itemDef \
	{ \
		name options_color_box \
		ownerdraw 503 \
		dvar pDvar \
		text "@COD2X_XRAY_TEAM_COLOR" \
		rect 180 pY 50 11 0 0 \
		origin OPTIONS_COLOR_ORIGIN \
		textstyle OPTIONS_ITEM_TEXT_STYLE \
		textscale OPTIONS_TEXT_SCALE \
		textaligny 10 \
		visible 1 \
		decoration \
	} \
	itemDef \
	{ \
		name options_use_team_color \
		ownerdraw 505 \
		dvar pDvar \
		text "@COD2X_XRAY_USE_TEAM_COLOR" \
		rect 236 pY 64 11 0 0 \
		origin OPTIONS_COLOR_ORIGIN \
		textstyle OPTIONS_ITEM_TEXT_STYLE \
		textscale OPTIONS_NOTE_SCALE \
		textaligny 9 \
		forecolor OPTIONS_TAB_COLOR \
		backcolor OPTIONS_TAB_BACKCOLOR \
		bordercolor OPTIONS_TAB_BORDERCOLOR \
		visible 1 \
		decoration \
	}
// Two colors of two cvars (one reset button each), disabled while pTest does not have one of pValues
#define OPTIONS_COLOR2_DIM(pY, pText, pDvar1, pDvar2, pDescription, pTest, pValues, pReason) \
	OPTIONS_LABEL(pY, pText, dvarTest pTest enableDvar { pValues }) \
	OPTIONS_COLOR_HOVER(pY, pDvar1, pDescription, dvarTest pTest enableDvar { pValues }) \
	OPTIONS_RESET_BUTTON(pY, pDvar1, dvarTest pTest enableDvar { pValues }) \
	OPTIONS_COLOR_BOX(180, pY, pDvar1, dvarTest pTest enableDvar { pValues }) \
	OPTIONS_RESET_BUTTON_AT(235, pY, pDvar2, dvarTest pTest enableDvar { pValues }) \
	OPTIONS_COLOR_BOX(250, pY, pDvar2, dvarTest pTest enableDvar { pValues }) \
	OPTIONS_DISABLED_HOVER(pY, pDvar1, pDescription, pReason, dvarTest pTest hideDvar { pValues })

// A key of a command. The section needs OPTIONS_BIND_STATUS and "uiScript loadControls" in its open script.
#define OPTIONS_BIND(pY, pText, pCommand) \
	OPTIONS_LABEL(pY, pText, OPTIONS_NO_KEYWORDS) \
	itemDef \
	{ \
		name options_bind \
		type ITEM_TYPE_BIND \
		text " " \
		dvar pCommand \
		rect 0 pY OPTIONS_BIND_SIZE 0 0 \
		OPTIONS_ROW_STYLE \
		textalignx OPTIONS_BIND_ALIGN_X \
		mouseEnter { OPTIONS_HOVER_SCRIPT("", "", "") show keyBindStatus; } \
		mouseExit { hide keyBindStatus; } \
		action { play "mouse_click"; } \
	}

// How to change a key, in the place of the description (the engine draws the text, UI_KEYBINDSTATUS). The engine also
// draws the text of the item in front of it: a space (the vanilla menus have "-").
#define OPTIONS_BIND_STATUS \
	itemDef \
	{ \
		name keyBindStatus \
		rect OPTIONS_PANEL_X 16 OPTIONS_PANEL_WIDTH 30 0 0 \
		ownerdraw UI_KEYBINDSTATUS \
		text " " \
		forecolor 1 .75 0 1 \
		textscale OPTIONS_HEADING_SCALE \
		textalignx 0 \
		textalign ITEM_ALIGN_LEFT \
		textaligny 20 \
		visible 0 \
		decoration \
	}

// A button in the middle of the rows, with its description on the right side
#define OPTIONS_BUTTON_EX(pY, pText, pDescription, pScript, pExtra) \
	itemDef \
	{ \
		name options_button \
		text pText \
		type ITEM_TYPE_BUTTON \
		style UI_BUTTON_STYLE \
		textstyle UI_BUTTON_TEXT_STYLE \
		rect 75 pY 170 16 0 0 \
		origin OPTIONS_ROWS_ORIGIN \
		textalign ITEM_ALIGN_CENTER \
		textscale OPTIONS_BUTTON_SCALE \
		textalignx 85 \
		textaligny 12 \
		forecolor UI_BUTTON_TEXT_COLOR \
		backcolor UI_BUTTON_BACK_COLOR \
		border 1 \
		bordersize 1 \
		bordercolor OPTIONS_TAB_BORDERCOLOR \
		visible 1 \
		textfont UI_FONT_NORMAL \
		mouseEnter { OPTIONS_HOVER_SCRIPT(pDescription, "", "") } \
		action { play "mouse_click"; pScript } \
		pExtra \
	}
#define OPTIONS_BUTTON(pY, pText, pDescription, pScript) \
	OPTIONS_BUTTON_EX(pY, pText, pDescription, pScript, OPTIONS_NO_KEYWORDS)
