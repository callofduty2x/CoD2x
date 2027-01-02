#include "fpstune.h"
#include "fpstune_internal.h"

#include <limits.h>
#include <math.h>

#include "shared.h"
#include "drawing.h"

// Drawing of fpstune: the lines of fpstune_text.cpp, and right of their table the matrix of all combinations.

#define FPSTUNE_DRAW_SCALE          0.1425f     // of the text, smaller when the table and the matrix do not fit the screen
#define FPSTUNE_DRAW_LEFT           8.0f
#define FPSTUNE_DRAW_TOP            70.0f       // under the console lines of the top
#define FPSTUNE_DRAW_PADDING        6.0f
#define FPSTUNE_DRAW_HEAT_FPS       80.0f       // unevenness that is fully red in the matrix
#define FPSTUNE_DRAW_HEAT_LESS      0.2f        // ... the same for the max FPS: this part less than the most FPS
#define FPSTUNE_DRAW_HEAD_LINES     2           // the head of the matrix: priority, processors

// Matrix of all combinations: a row for every sleep type and timer, a column for every priority and processor choice
typedef struct {
    int rows[FPSTUNE_VALUES * FPSTUNE_VALUES][2];   // value indexes of FPSTUNE_LIMITER, FPSTUNE_TIMER
    int columns[FPSTUNE_VALUES * FPSTUNE_VALUES][2];// value indexes of FPSTUNE_PRIORITY, FPSTUNE_AFFINITY
    int rowCount;
    int columnCount;
    float labelWidth;
    float cellWidth;
    float width;
} fpstune_draw_matrix_t;

// Places on the screen. In units of the 640x480 screen from the left top viewable edge, the full* ones in pixels.
typedef struct {
    float fullX, fullY, fullW;
    float unit;                             // pixels of one unit
    float scale;                            // of the text
    float k;                                // ... compared with FPSTUNE_DRAW_SCALE
    float lineHeight;
    int firstRow, lastRow;                  // lines of the table, -1 = there is none
    float columnX[FPSTUNE_CELLS];           // from the left edge of the texts
    bool matrixShown;
    float matrixX;                          // from the left edge of the texts
    fpstune_draw_matrix_t matrix;
} fpstune_draw_layout_t;

static float fpstune_draw_colors[FPSTUNE_COLORS][4] = {
    { 0.85f, 0.85f, 0.85f, 1.0f },
    { 1.0f, 0.8f, 0.3f, 1.0f },
    { 0.55f, 0.55f, 0.55f, 1.0f },
    { 1.0f, 1.0f, 1.0f, 1.0f },
    { 0.4f, 1.0f, 0.4f, 1.0f },
    { 1.0f, 0.4f, 0.35f, 1.0f },
};


static float fpstune_draw_getTextWidth(const char* text, float scale)
{
    return UI_TextWidth(text, INT_MAX, fontConsole, scale);
}

static float fpstune_draw_max(float a, float b)
{
    return a > b ? a : b;
}

// A text on a line of the screen, x from the left edge of the texts
static void fpstune_draw_text(const fpstune_draw_layout_t* layout, const char* text, float x, int line, int color)
{
    float y = FPSTUNE_DRAW_TOP + FPSTUNE_DRAW_PADDING + (line + 1) * layout->lineHeight - 2;
    UI_DrawText(text, INT_MAX, fontConsole, FPSTUNE_DRAW_LEFT + FPSTUNE_DRAW_PADDING + x, y, HORIZONTAL_ALIGN_LEFT, VERTICAL_ALIGN_TOP,
        layout->scale, fpstune_draw_colors[color], TEXT_STYLE_NORMAL);
}

// A filled rectangle, in screen pixels
static void fpstune_draw_rect(float x, float y, float w, float h, const float* color)
{
    R_AddCmdDrawStretchPic(x, y, w, h, 0, 0, 0, 0, color, shaderWhite);
}

// Frame around a rectangle, in screen pixels
static void fpstune_draw_frame(float x, float y, float w, float h, float size, const float* color)
{
    fpstune_draw_rect(x, y, w, size, color);
    fpstune_draw_rect(x, y + h - size, w, size, color);
    fpstune_draw_rect(x, y, size, h, color);
    fpstune_draw_rect(x + w - size, y, size, h, color);
}

// Left edge of the texts and top of a line, in screen pixels
static float fpstune_draw_getTextX(const fpstune_draw_layout_t* layout)
{
    return layout->fullX + (FPSTUNE_DRAW_LEFT + FPSTUNE_DRAW_PADDING) * layout->unit;
}

static float fpstune_draw_getLineY(const fpstune_draw_layout_t* layout, int line)
{
    return layout->fullY + (FPSTUNE_DRAW_TOP + FPSTUNE_DRAW_PADDING + line * layout->lineHeight) * layout->unit;
}

// Pairs of the value indexes of two settings, in the order of the values of the cvars. Returns their number.
static int fpstune_draw_getPairs(int settingA, int settingB, int pairs[][2])
{
    int count = 0;

    for (int a = 0; a < FPSTUNE_VALUES; a++) {
        int indexA = fpstune_settings_getValueIndex(settingA, a);
        for (int b = 0; b < FPSTUNE_VALUES && indexA >= 0; b++) {
            int indexB = fpstune_settings_getValueIndex(settingB, b);
            if (indexB < 0) continue;
            pairs[count][0] = indexA;
            pairs[count][1] = indexB;
            count++;
        }
    }
    return count;
}

// Rows and columns of the matrix and its size with the text scale
static void fpstune_draw_layoutMatrix(fpstune_draw_matrix_t* matrix, float scale, float k)
{
    const fpstune_setting_t* limiter = &fpstune_settings[FPSTUNE_LIMITER];
    const fpstune_setting_t* affinity = &fpstune_settings[FPSTUNE_AFFINITY];

    matrix->rowCount = fpstune_draw_getPairs(FPSTUNE_LIMITER, FPSTUNE_TIMER, matrix->rows);
    matrix->columnCount = fpstune_draw_getPairs(FPSTUNE_PRIORITY, FPSTUNE_AFFINITY, matrix->columns);
    matrix->labelWidth = fpstune_draw_getTextWidth("processors", scale);
    for (int v = 0; v < limiter->count; v++) {
        const char* name = fpstune_settings_getValueName(FPSTUNE_LIMITER, limiter->values[v]);
        matrix->labelWidth = fpstune_draw_max(matrix->labelWidth, fpstune_draw_getTextWidth(name, scale));
    }
    matrix->cellWidth = fpstune_draw_getTextWidth("999 - 999", scale);
    for (int v = 0; v < affinity->count; v++) {
        const char* name = fpstune_settings_getShortName(FPSTUNE_AFFINITY, affinity->values[v]);
        matrix->cellWidth = fpstune_draw_max(matrix->cellWidth, fpstune_draw_getTextWidth(name, scale));
    }
    matrix->cellWidth += 6 * k;
    matrix->labelWidth += 8 * k;
    matrix->width = matrix->labelWidth + matrix->columnCount * matrix->cellWidth;
}

// Columns of the table and the matrix with the text scale. Returns their width.
static float fpstune_draw_layoutColumns(fpstune_draw_layout_t* layout, float scale)
{
    // The same size the whole time: they do not depend on what is measured or noted
    static const char* notes[] = { "<- BETTER, USED NOW", "<- USED (your setting)", "(your setting before)", "<- testing (your setting)",
        "(your setting)", "<- testing", "nothing to choose from", "not tested" };
    float widths[FPSTUNE_CELLS] = {};
    float k = scale / FPSTUNE_DRAW_SCALE;

    layout->scale = scale;
    layout->k = k;

    // The names and the commands of the values (the titles of the settings run over the commands)
    for (int i = layout->firstRow; i <= layout->lastRow && layout->firstRow >= 0; i++) {
        const fpstune_line_t* line = &fpstune_text_lines[i];
        if (!line->cells[FPSTUNE_CELL_COMMAND][0]) {
            continue;
        }
        for (int c = FPSTUNE_CELL_NAME; c <= FPSTUNE_CELL_COMMAND; c++) {
            widths[c] = fpstune_draw_max(widths[c], fpstune_draw_getTextWidth(line->cells[c], scale));
        }
    }
    for (int i = 0; i < (int)(sizeof(notes) / sizeof(notes[0])); i++) {
        widths[FPSTUNE_CELL_NOTE] = fpstune_draw_max(widths[FPSTUNE_CELL_NOTE], fpstune_draw_getTextWidth(notes[i], scale));
    }

    float x = 0;
    for (int c = 0; c < FPSTUNE_CELLS; c++) {
        if (c) x += 14 * k;
        layout->columnX[c] = x;
        x += widths[c];
    }
    if (!layout->matrixShown) {
        return x;
    }
    fpstune_draw_layoutMatrix(&layout->matrix, scale, k);
    layout->matrixX = x + 24 * k;
    return layout->matrixX + layout->matrix.width;
}

static void fpstune_draw_computeLayout(fpstune_draw_layout_t* layout)
{
    float fullH = 480;

    memset(layout, 0, sizeof(*layout));
    layout->fullW = 640;
    CalcScreenPlacement(&layout->fullX, &layout->fullY, &layout->fullW, &fullH, HORIZONTAL_ALIGN_FULLSCREEN, VERTICAL_ALIGN_FULLSCREEN);
    layout->unit = fullH / 480.0f;

    // The matrix is right of the table, from the head of the table on
    layout->firstRow = layout->lastRow = -1;
    for (int i = 0; i < fpstune_text_count && layout->firstRow < 0; i++) {
        if (fpstune_text_lines[i].matrix) layout->firstRow = layout->lastRow = i;
    }
    while (layout->firstRow >= 0 && layout->lastRow + 1 < fpstune_text_count && fpstune_text_lines[layout->lastRow + 1].type == FPSTUNE_LINE_ROW) {
        layout->lastRow++;
    }
    layout->matrixShown = layout->firstRow >= 0 && fpstune_count > 0 && !fpstune_test_isTimerOnly(&fpstune_test);

    // The text is made smaller when the columns do not fit the screen; the texts over the whole width may run over it
    float available = layout->fullW / layout->unit - (FPSTUNE_DRAW_LEFT + FPSTUNE_DRAW_PADDING) * 2;
    float width = fpstune_draw_layoutColumns(layout, FPSTUNE_DRAW_SCALE);
    if (width > available) {
        fpstune_draw_layoutColumns(layout, FPSTUNE_DRAW_SCALE * available / width);
    }
    layout->lineHeight = UI_TextHeight(fontConsole, layout->scale) + 2.0f;
}

// The background over the whole width of the screen and the lines
static void fpstune_draw_lines(const fpstune_draw_layout_t* layout)
{
    static const float colorBackground[4] = { 0.0f, 0.0f, 0.0f, 0.88f };
    static const float colorBar[4] = { 1.0f, 0.8f, 0.3f, 1.0f };
    static const float colorBarBack[4] = { 1.0f, 1.0f, 1.0f, 0.15f };
    static const float colorMarked[4] = { 1.0f, 1.0f, 1.0f, 0.09f };
    const float unit = layout->unit, lineHeight = layout->lineHeight, padding = FPSTUNE_DRAW_PADDING;
    float rowWidth = layout->fullW / unit - FPSTUNE_DRAW_LEFT * 2 - padding;    // marked rows and the progress bar

    int boxLines = fpstune_text_count;
    int matrixEnd = layout->firstRow + FPSTUNE_DRAW_HEAD_LINES + layout->matrix.rowCount * FPSTUNE_MATRIX_LINES;
    if (layout->matrixShown && matrixEnd > boxLines) boxLines = matrixEnd;
    fpstune_draw_rect(layout->fullX, layout->fullY + FPSTUNE_DRAW_TOP * unit, layout->fullW, (boxLines * lineHeight + padding * 2) * unit, colorBackground);

    for (int i = 0; i < fpstune_text_count; i++) {
        const fpstune_line_t* line = &fpstune_text_lines[i];
        float y = fpstune_draw_getLineY(layout, i);

        if (line->marked) {
            // Only under the table, not under the matrix
            bool inTable = layout->matrixShown && i >= layout->firstRow && i <= layout->lastRow;
            float w = inTable ? layout->matrixX - 12 * layout->k + padding : rowWidth + padding;
            fpstune_draw_rect(layout->fullX + (FPSTUNE_DRAW_LEFT + padding * 0.5f) * unit, y, w * unit, lineHeight * unit, colorMarked);
        }
        switch (line->type) {
            case FPSTUNE_LINE_TEXT:
                fpstune_draw_text(layout, line->text, 0, i, line->color);
                break;

            case FPSTUNE_LINE_BAR: {
                float progress = fpstune_text_progress < 0 ? 0 : (fpstune_text_progress > 1 ? 1 : fpstune_text_progress);
                float barX = fpstune_draw_getTextX(layout), barY = y + lineHeight * 0.3f * unit;
                float barW = (rowWidth - padding) * unit, barH = lineHeight * 0.4f * unit;
                fpstune_draw_rect(barX, barY, barW, barH, colorBarBack);
                fpstune_draw_rect(barX, barY, barW * progress, barH, colorBar);
                break;
            }

            default:
                for (int c = 0; c < FPSTUNE_CELLS; c++) {
                    if (line->cells[c][0]) fpstune_draw_text(layout, line->cells[c], layout->columnX[c], i, line->color);
                }
                break;
        }
    }
}

// Color of a cell of the matrix, green - yellow - red: the unevenness, for the max FPS (mostFps) how much less than the most FPS it has
static void fpstune_draw_getHeatColor(const fpstune_stats_t* stats, float mostFps, float* color)
{
    float t;

    if (mostFps > 0) {
        t = (1.0f - stats->fps / mostFps) / FPSTUNE_DRAW_HEAT_LESS;
    } else {
        t = logf(1.0f + fpstune_draw_max(fpstune_stats_getUnevenness(stats), 0)) / logf(1.0f + FPSTUNE_DRAW_HEAT_FPS);
    }
    if (t > 1) t = 1;

    if (t < 0.5f) {
        t *= 2;
        color[0] = 0.2f + 0.65f * t;
        color[1] = 0.7f;
    } else {
        t = (t - 0.5f) * 2;
        color[0] = 0.85f;
        color[1] = 0.7f - 0.5f * t;
    }
    color[2] = 0.15f;
    color[3] = 0.45f;
}

// The head of the matrix: a line with the priorities, each once over all its columns, and a line with the processors
static void fpstune_draw_matrixHead(const fpstune_draw_layout_t* layout)
{
    const fpstune_draw_matrix_t* matrix = &layout->matrix;

    for (int h = 0; h < FPSTUNE_DRAW_HEAD_LINES; h++) {
        int line = layout->firstRow + h;
        int setting = h ? FPSTUNE_AFFINITY : FPSTUNE_PRIORITY;

        fpstune_draw_text(layout, h ? "processors" : "priority", layout->matrixX, line, FPSTUNE_COLOR_DIM);
        for (int c = 0, span; c < matrix->columnCount; c += span) {
            span = 1;
            while (!h && c + span < matrix->columnCount && matrix->columns[c + span][0] == matrix->columns[c][0]) span++;

            const char* text = fpstune_settings_getShortName(setting, fpstune_settings[setting].values[matrix->columns[c][h]]);
            float x = layout->matrixX + matrix->labelWidth + c * matrix->cellWidth;
            fpstune_draw_text(layout, text, x + (span * matrix->cellWidth - fpstune_draw_getTextWidth(text, layout->scale)) / 2, line,
                h ? FPSTUNE_COLOR_DIM : FPSTUNE_COLOR_TITLE);
        }
    }
}

// A cell of the matrix: average and min - max with the limit, average without it; the color is how evenly the limit is held.
// For the max FPS (mostFps) only the average and min - max without the limit, the color is the average.
static void fpstune_draw_matrixCell(const fpstune_draw_layout_t* layout, int combination, float x, int line, float mostFps)
{
    static const float colorEmpty[4] = { 1.0f, 1.0f, 1.0f, 0.05f };
    static const float colorBefore[4] = { 0.6f, 0.6f, 0.6f, 1.0f };
    // Every line ends at the right edge of its usual text centered in the cell: the digits are under each other
    static const char* templates[FPSTUNE_MATRIX_LINES] = { "250.0", "999 - 999", "999" };
    bool limited = fpstune_test_hasMode(&fpstune_test, FPSTUNE_MODE_LIMIT);
    const fpstune_stats_t* noLimit = &fpstune_stats[combination][FPSTUNE_MODE_FREE];
    const fpstune_stats_t* stats = limited ? &fpstune_stats[combination][FPSTUNE_MODE_LIMIT] : noLimit;
    float unit = layout->unit, cellWidth = layout->matrix.cellWidth;

    float rectX = fpstune_draw_getTextX(layout) + (x + 1) * unit, rectY = fpstune_draw_getLineY(layout, line) + 0.5f * unit;
    float rectW = (cellWidth - 2) * unit, rectH = (layout->lineHeight * FPSTUNE_MATRIX_LINES - 1) * unit;
    float heat[4];
    if (stats->count) {
        fpstune_draw_getHeatColor(stats, mostFps, heat);
    }
    fpstune_draw_rect(rectX, rectY, rectW, rectH, stats->count ? heat : colorEmpty);

    if (fpstune_state == FPSTUNE_TESTING && combination == fpstune_order[fpstune_position]) {
        fpstune_draw_frame(rectX, rectY, rectW, rectH, unit, fpstune_draw_colors[FPSTUNE_COLOR_ACTIVE]);
    } else if (fpstune_finished && combination == fpstune_best) {
        fpstune_draw_frame(rectX, rectY, rectW, rectH, unit, fpstune_draw_colors[FPSTUNE_COLOR_GOOD]);
    } else if (fpstune_finished && combination == 0) {
        fpstune_draw_frame(rectX, rectY, rectW, rectH, unit, colorBefore);
    }

    for (int part = 0; part < FPSTUNE_MATRIX_LINES; part++) {
        const char* text = "";
        if (part == 0 && stats->count) text = va("%.1f", stats->fps);
        if (part == 1 && stats->count) text = va("%.0f - %.0f", stats->minFps, stats->maxFps);
        if (part == 2 && limited && noLimit->count) text = va("%.0f", noLimit->fps);
        if (!text[0]) continue;
        float end = x + (cellWidth + fpstune_draw_getTextWidth(templates[part], layout->scale)) / 2;
        fpstune_draw_text(layout, text, end - fpstune_draw_getTextWidth(text, layout->scale), line + part,
            part == 2 ? FPSTUNE_COLOR_DIM : FPSTUNE_COLOR_ACTIVE);
    }
}

static void fpstune_draw_matrix(const fpstune_draw_layout_t* layout)
{
    const fpstune_draw_matrix_t* matrix = &layout->matrix;

    // The most FPS, only for the test of the max FPS
    float mostFps = 0;
    for (int c = 0; c < fpstune_count && fpstune_test.goal == FPSTUNE_GOAL_MAX; c++) {
        mostFps = fpstune_draw_max(mostFps, fpstune_stats[c][FPSTUNE_MODE_FREE].fps);
    }

    fpstune_draw_matrixHead(layout);
    for (int r = 0; r < matrix->rowCount; r++) {
        int line = layout->firstRow + FPSTUNE_DRAW_HEAD_LINES + r * FPSTUNE_MATRIX_LINES;
        const int* row = matrix->rows[r];
        const char* sleep = fpstune_settings_getValueName(FPSTUNE_LIMITER, fpstune_settings[FPSTUNE_LIMITER].values[row[0]]);
        const char* timer = fpstune_settings_getValueName(FPSTUNE_TIMER, fpstune_settings[FPSTUNE_TIMER].values[row[1]]);

        fpstune_draw_text(layout, sleep, layout->matrixX, line, FPSTUNE_COLOR_TEXT);
        fpstune_draw_text(layout, va("timer %s", timer), layout->matrixX, line + 1, FPSTUNE_COLOR_DIM);
        for (int c = 0; c < matrix->columnCount; c++) {
            const int* column = matrix->columns[c];
            int combination = row[0] * fpstune_settings_getStep(FPSTUNE_LIMITER) + row[1] * fpstune_settings_getStep(FPSTUNE_TIMER) +
                column[0] * fpstune_settings_getStep(FPSTUNE_PRIORITY) + column[1] * fpstune_settings_getStep(FPSTUNE_AFFINITY);
            fpstune_draw_matrixCell(layout, combination, layout->matrixX + matrix->labelWidth + c * matrix->cellWidth, line, mostFps);
        }
    }
}

/** Draws the state of the tuning in the left top corner of the screen. */
void fpstune_draw()
{
    if (fpstune_state == FPSTUNE_IDLE || !fpstune_text_count) {
        return;
    }

    fpstune_draw_layout_t layout;
    fpstune_draw_computeLayout(&layout);
    fpstune_draw_lines(&layout);
    if (layout.matrixShown) {
        fpstune_draw_matrix(&layout);
    }
}
