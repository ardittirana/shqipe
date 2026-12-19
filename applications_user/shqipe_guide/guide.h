/*
 * SHQIPE Guide: the manual on the device. A chapter list, then pages of text.
 *
 * shqipe_guide.c  entry point, input, the saved reading position
 * guide_text.c    chapter index, word wrap and reading lines from the card
 * guide_draw.c    everything drawn on the screen
 *
 * The text is /ext/apps_data/shqipe_guide/pages.txt (format: see the top of that
 * file). It is never loaded whole: opening the app indexes the chapters, opening
 * a chapter indexes its wrapped lines, and a page reads only its own lines.
 */
#pragma once

#include <furi.h>
#include <gui/gui.h>
#include <input/input.h>
#include <storage/storage.h>

#define GUIDE_DIR  EXT_PATH("apps_data/shqipe_guide")
#define PAGES_FILE GUIDE_DIR "/pages.txt"
#define LAST_FILE  GUIDE_DIR "/last.txt"

#define TITLE_LEN    32
#define LINE_LEN     64 // bytes of one wrapped line, terminator included
#define PAGE_LINES   5
#define LIST_ROWS    5
#define TEXT_WIDTH   121 // px; the scrollbar takes the rest
#define MAX_CHAPTERS 64
#define MAX_LINES    2048
#define FIRST_GLYPH  ' '
#define GLYPH_COUNT  95 // printable ASCII, all the firmware font has

typedef struct {
    uint32_t body_start; // file offset of the first byte after the title line
    uint32_t body_len;
    char title[TITLE_LEN];
} Chapter;

// One line as wrapped for the screen; the offset counts from the chapter body
typedef struct {
    uint16_t offset;
    uint8_t len;
} TextLine;

typedef enum {
    ScreenLoading,
    ScreenMissing,
    ScreenList,
    ScreenReader,
} Screen;

// Everything the draw callback reads. Written only with the mutex held.
typedef struct {
    Screen screen;
    bool file_found;

    // chapter list; when a reading position is saved, row 0 is "Continue"
    size_t chapter_count;
    size_t list_sel;
    size_t list_top;
    bool has_bookmark;
    size_t bookmark_chapter;
    size_t bookmark_line;

    // reader
    size_t chapter;
    size_t line_count;
    size_t line_top;
    char rows[PAGE_LINES][LINE_LEN];

    // px each character advances in FontSecondary, captured by the first draw
    bool metrics_ready;
    uint8_t advance[GLYPH_COUNT];
} GuideState;

typedef struct {
    GuideState s;
    FuriMutex* mutex;
    FuriMessageQueue* input_queue;
    ViewPort* view_port;
    Gui* gui;
    Storage* storage;
    bool running;

    // Fixed once the list is on screen, so the draw callback may read the titles
    Chapter* chapters;

    // app thread only
    TextLine* lines;
    size_t lines_cap;
    File* file; // pages.txt, open while a chapter is on screen
    char scratch[PAGE_LINES][LINE_LEN];
} Guide;

static inline size_t guide_max_top(size_t line_count) {
    return line_count > PAGE_LINES ? line_count - PAGE_LINES : 0;
}

static inline size_t guide_page_count(size_t line_count) {
    return line_count ? (line_count + PAGE_LINES - 1) / PAGE_LINES : 1;
}

// The page the top line belongs to; the end of the chapter is always the last page
static inline size_t guide_page_number(size_t line_top, size_t line_count) {
    if(line_top >= guide_max_top(line_count)) return guide_page_count(line_count);
    return line_top / PAGE_LINES + 1;
}

/* guide_text.c */
// Fills app->chapters. Returns false if pages.txt cannot be opened.
bool guide_index_chapters(Guide* app, size_t* chapter_count);
// Wraps one chapter into app->lines and returns the number of lines. Needs app->file.
size_t guide_wrap_chapter(Guide* app, const Chapter* chapter);
// Reads the lines of one page into app->scratch. Needs app->file.
void guide_read_page(Guide* app, const Chapter* chapter, size_t line_top, size_t line_count);

/* guide_draw.c */
void guide_draw_callback(Canvas* canvas, void* context);
