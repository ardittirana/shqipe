/*
 * Layout (128x64):
 *   y 0..11   title in bold, position at the right ("3/12"), a rule;
 *             baseline 8 keeps descenders off the rule
 *   y 12..63  five rows of 10 px; the scrollbar sits in the last 4 px
 * A reader needs the room for text, so these screens draw no button hints.
 */
#include "guide.h"

#include <gui/elements.h>

#define TITLE_Y       8
#define ROW_HEIGHT    10
#define ROWS_TOP      13
#define SCROLLBAR_X   127
#define SCROLLBAR_H   50
#define LIST_TEXT_MAX 116

// Runs once. The wrap (app thread) adds these advances up, as u8g2 does for a string.
static void capture_metrics(Canvas* canvas, GuideState* s) {
    canvas_set_font(canvas, FontSecondary);
    for(size_t i = 0; i < GLYPH_COUNT; i++) {
        s->advance[i] = (uint8_t)canvas_glyph_width(canvas, FIRST_GLYPH + i);
    }
    s->metrics_ready = true;
}

static void draw_centered(Canvas* canvas, int32_t y, const char* text) {
    canvas_draw_str_aligned(canvas, 64, y, AlignCenter, AlignBottom, text);
}

// Draws the position at the right and returns the width left for the title
static size_t draw_position(Canvas* canvas, size_t current, size_t total) {
    char position[16];
    snprintf(position, sizeof(position), "%u/%u", (unsigned)current, (unsigned)total);
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 127, TITLE_Y, AlignRight, AlignBottom, position);
    canvas_draw_line(canvas, 0, 11, 127, 11);
    return 127 - canvas_string_width(canvas, position) - 5;
}

// Bold if it fits, else the smaller font, else cut with "..."
static void draw_title(Canvas* canvas, const char* title, size_t max_width) {
    canvas_set_font(canvas, FontPrimary);
    if(canvas_string_width(canvas, title) > max_width) canvas_set_font(canvas, FontSecondary);
    FuriString* text = furi_string_alloc_set(title);
    elements_string_fit_width(canvas, text, max_width);
    canvas_draw_str(canvas, 1, TITLE_Y, furi_string_get_cstr(text));
    furi_string_free(text);
    canvas_set_font(canvas, FontSecondary);
}

static void draw_loading(Canvas* canvas) {
    draw_centered(canvas, 36, "Opening the guide...");
}

static void draw_missing(Canvas* canvas, const GuideState* s) {
    canvas_set_font(canvas, FontPrimary);
    draw_centered(canvas, 11, s->file_found ? "Guide has no chapters" : "Guide text not found");
    canvas_set_font(canvas, FontSecondary);
    draw_centered(canvas, 24, "Expected on the card at:");
    draw_centered(canvas, 36, "/ext/apps_data/");
    draw_centered(canvas, 46, "shqipe_guide/pages.txt");
    draw_centered(canvas, 62, "Press Back to leave");
}

static void draw_list_row(Canvas* canvas, const Guide* app, size_t row, size_t index) {
    const GuideState* s = &app->s;
    int32_t y = ROWS_TOP + row * ROW_HEIGHT;
    FuriString* label = furi_string_alloc();
    if(s->has_bookmark && index == 0) {
        furi_string_printf(label, "Continue: %s", app->chapters[s->bookmark_chapter].title);
    } else {
        furi_string_set(label, app->chapters[index - (s->has_bookmark ? 1 : 0)].title);
    }
    if(index == s->list_sel) {
        canvas_draw_rbox(canvas, 0, y, 123, ROW_HEIGHT, 1);
        canvas_set_color(canvas, ColorWhite);
    }
    elements_string_fit_width(canvas, label, LIST_TEXT_MAX);
    canvas_draw_str(canvas, 3, y + 8, furi_string_get_cstr(label));
    canvas_set_color(canvas, ColorBlack);
    furi_string_free(label);
}

static void draw_list(Canvas* canvas, const Guide* app) {
    const GuideState* s = &app->s;
    size_t rows = s->chapter_count + (s->has_bookmark ? 1 : 0);
    size_t title_width = draw_position(canvas, s->list_sel + 1, rows);
    draw_title(canvas, "Guide", title_width);
    for(size_t row = 0; row < LIST_ROWS && s->list_top + row < rows; row++) {
        draw_list_row(canvas, app, row, s->list_top + row);
    }
    if(rows > LIST_ROWS) {
        elements_scrollbar_pos(canvas, SCROLLBAR_X, ROWS_TOP, SCROLLBAR_H, s->list_sel, rows);
    }
}

static void draw_reader(Canvas* canvas, const Guide* app) {
    const GuideState* s = &app->s;
    size_t pages = guide_page_count(s->line_count);
    size_t page = guide_page_number(s->line_top, s->line_count);
    size_t title_width = draw_position(canvas, page, pages);
    draw_title(canvas, app->chapters[s->chapter].title, title_width);
    if(s->line_count == 0) {
        draw_centered(canvas, 36, "This chapter is empty");
        return;
    }
    for(size_t row = 0; row < PAGE_LINES; row++) {
        canvas_draw_str(canvas, 1, ROWS_TOP + row * ROW_HEIGHT + 8, s->rows[row]);
    }
    if(pages > 1) {
        elements_scrollbar_pos(canvas, SCROLLBAR_X, ROWS_TOP, SCROLLBAR_H, page - 1, pages);
    }
}

void guide_draw_callback(Canvas* canvas, void* context) {
    Guide* app = context;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    if(!app->s.metrics_ready) capture_metrics(canvas, &app->s);
    canvas_clear(canvas);
    canvas_set_color(canvas, ColorBlack);
    canvas_set_font(canvas, FontSecondary);
    switch(app->s.screen) {
    case ScreenLoading:
        draw_loading(canvas);
        break;
    case ScreenMissing:
        draw_missing(canvas, &app->s);
        break;
    case ScreenList:
        draw_list(canvas, app);
        break;
    default:
        draw_reader(canvas, app);
        break;
    }
    furi_mutex_release(app->mutex);
}
