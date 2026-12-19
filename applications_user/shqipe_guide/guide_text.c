#include "guide.h"

#define CHUNK_SIZE 1024 // heap; one storage call per chunk

/* ------------------------------------------------------------ chapter index */

typedef enum {
    LineStart,
    LineAfterHash,
    LineTitle,
    LineText,
} LineKind;

typedef struct {
    Chapter* chapters;
    size_t count;
    size_t cap;
    LineKind kind;
    uint32_t line_start;
    size_t title_len;
} Indexer;

static void indexer_begin_chapter(Indexer* ix) {
    if(ix->count == ix->cap) {
        ix->cap = ix->cap ? ix->cap * 2 : 16;
        ix->chapters = realloc(ix->chapters, ix->cap * sizeof(Chapter)); //-V701
    }
    if(ix->count) {
        Chapter* previous = &ix->chapters[ix->count - 1];
        previous->body_len = ix->line_start - previous->body_start;
    }
    Chapter* chapter = &ix->chapters[ix->count++];
    memset(chapter, 0, sizeof(Chapter));
    ix->title_len = 0;
}

// A chapter starts at a line that begins with "# "; text before the first one is ignored
static void indexer_byte(Indexer* ix, uint32_t pos, char c) {
    switch(ix->kind) {
    case LineStart:
        ix->line_start = pos;
        ix->kind = (c == '#') ? LineAfterHash : LineText;
        break;
    case LineAfterHash:
        if(c == ' ' && ix->count < MAX_CHAPTERS) {
            indexer_begin_chapter(ix);
            ix->kind = LineTitle;
        } else {
            ix->kind = LineText;
        }
        break;
    case LineTitle:
        if(c != '\n' && c != '\r' && ix->title_len < TITLE_LEN - 1) {
            ix->chapters[ix->count - 1].title[ix->title_len++] = c;
        }
        break;
    default:
        break;
    }
    if(c == '\n') {
        if(ix->kind == LineTitle) ix->chapters[ix->count - 1].body_start = pos + 1;
        ix->kind = LineStart;
    }
}

static void indexer_finish(Indexer* ix, uint32_t file_size) {
    if(ix->count == 0) return;
    Chapter* last = &ix->chapters[ix->count - 1];
    if(ix->kind == LineTitle) last->body_start = file_size; // title on the last line, no text
    last->body_len = file_size - last->body_start;
}

bool guide_index_chapters(Guide* app, size_t* chapter_count) {
    Indexer ix = {0};
    File* file = storage_file_alloc(app->storage);
    bool found = storage_file_open(file, PAGES_FILE, FSAM_READ, FSOM_OPEN_EXISTING);
    if(found) {
        char* chunk = malloc(CHUNK_SIZE);
        uint32_t pos = 0;
        size_t got;
        while((got = storage_file_read(file, chunk, CHUNK_SIZE)) > 0) {
            for(size_t i = 0; i < got; i++)
                indexer_byte(&ix, pos++, chunk[i]);
        }
        indexer_finish(&ix, pos);
        free(chunk);
    }
    storage_file_close(file);
    storage_file_free(file);
    app->chapters = ix.chapters;
    *chapter_count = ix.count;
    return found;
}

/* ------------------------------------------------------------ word wrap */

/*
 * Every line of the file starts a new line on screen and is wrapped at spaces to
 * TEXT_WIDTH pixels. Blank lines separate paragraphs: several in a row show as one,
 * and none is shown at the top or the bottom of a chapter.
 *
 * Widths are sums of glyph advances, the figure canvas_string_width adds up too;
 * the table comes from the canvas (see guide_draw.c) because this runs on the app
 * thread, where there is no canvas to ask.
 */
typedef struct {
    Guide* app;
    size_t count;
    uint32_t line_start; // all offsets count from the chapter body
    uint32_t ink_end; // end of the last visible character of the line
    uint32_t break_at; // the last space of the line
    uint32_t break_text_end; // where the text before that space ends
    bool has_break;
    bool wrapped; // this line continues the one before
    bool last_was_blank;
    uint16_t width; // px from line_start to here
    uint16_t width_after_break;
} Wrap;

static uint16_t glyph_advance(const Guide* app, char c) {
    uint8_t code = (uint8_t)c;
    if(code < FIRST_GLYPH || code >= FIRST_GLYPH + GLYPH_COUNT) code = ' '; // shown as a space
    return app->s.advance[code - FIRST_GLYPH];
}

static bool lines_reserve(Guide* app, size_t count) {
    if(count <= app->lines_cap) return true;
    if(count > MAX_LINES) return false;
    size_t cap = app->lines_cap ? app->lines_cap * 2 : 64;
    app->lines = realloc(app->lines, cap * sizeof(TextLine)); //-V701
    app->lines_cap = cap;
    return true;
}

static void wrap_emit(Wrap* w, uint32_t end) {
    if(end > w->ink_end) end = w->ink_end; // drop spaces at the end
    size_t len = end > w->line_start ? end - w->line_start : 0;
    bool blank = (len == 0);
    if(blank && (w->count == 0 || w->last_was_blank)) return;
    if(!lines_reserve(w->app, w->count + 1)) return;
    w->app->lines[w->count++] = (TextLine){.offset = (uint16_t)w->line_start, .len = (uint8_t)len};
    w->last_was_blank = blank;
}

static void wrap_start_line(Wrap* w, uint32_t start, bool wrapped) {
    w->line_start = start;
    if(w->ink_end < start) w->ink_end = start;
    w->has_break = false;
    w->wrapped = wrapped;
    w->width = 0;
}

static bool wrap_overflows(const Wrap* w, uint32_t pos, uint16_t advance) {
    return w->width + advance > TEXT_WIDTH || pos - w->line_start >= LINE_LEN - 1;
}

static void wrap_byte(Wrap* w, uint32_t pos, char c) {
    if(c == '\n') {
        wrap_emit(w, pos);
        wrap_start_line(w, pos + 1, false);
        return;
    }
    if(c == ' ' && w->wrapped && pos == w->line_start) {
        wrap_start_line(w, pos + 1, true); // no space at the start of a continued line
        return;
    }
    uint16_t advance = glyph_advance(w->app, c);
    if(c == ' ' && wrap_overflows(w, pos, advance)) {
        wrap_emit(w, pos);
        wrap_start_line(w, pos + 1, true);
        return;
    }
    while(wrap_overflows(w, pos, advance)) {
        if(w->has_break) {
            // move the unfinished word to the next line
            uint16_t word_width = w->width_after_break;
            wrap_emit(w, w->break_text_end);
            wrap_start_line(w, w->break_at + 1, true);
            w->width = word_width;
        } else {
            // a single word wider than the screen is cut
            wrap_emit(w, pos);
            wrap_start_line(w, pos, true);
        }
    }
    w->width += advance;
    if(c == ' ') {
        w->has_break = true;
        w->break_at = pos;
        w->break_text_end = w->ink_end;
        w->width_after_break = 0;
    } else {
        w->width_after_break += advance;
        if((uint8_t)c > ' ') w->ink_end = pos + 1;
    }
}

size_t guide_wrap_chapter(Guide* app, const Chapter* chapter) {
    Wrap w = {.app = app};
    // line offsets are 16 bit: a chapter longer than 64 KiB is cut there
    uint32_t body_len = MIN(chapter->body_len, (uint32_t)UINT16_MAX);
    if(!storage_file_seek(app->file, chapter->body_start, true)) return 0;

    char* chunk = malloc(CHUNK_SIZE);
    uint32_t pos = 0;
    while(pos < body_len) {
        size_t want = MIN(body_len - pos, (uint32_t)CHUNK_SIZE);
        size_t got = storage_file_read(app->file, chunk, want);
        if(got == 0) break;
        for(size_t i = 0; i < got; i++)
            wrap_byte(&w, pos++, chunk[i]);
    }
    free(chunk);
    wrap_emit(&w, pos);
    if(w.count && app->lines[w.count - 1].len == 0) w.count--;
    return w.count;
}

/* ------------------------------------------------------------ one page */

static void read_line(Guide* app, const Chapter* chapter, const TextLine* line, char* text) {
    size_t got = 0;
    if(line->len && storage_file_seek(app->file, chapter->body_start + line->offset, true)) {
        got = storage_file_read(app->file, text, line->len);
    }
    text[got] = '\0';
    for(size_t i = 0; i < got; i++) {
        uint8_t code = (uint8_t)text[i];
        if(code < FIRST_GLYPH || code >= FIRST_GLYPH + GLYPH_COUNT) text[i] = ' ';
    }
}

void guide_read_page(Guide* app, const Chapter* chapter, size_t line_top, size_t line_count) {
    memset(app->scratch, 0, sizeof(app->scratch));
    for(size_t row = 0; row < PAGE_LINES && line_top + row < line_count; row++) {
        read_line(app, chapter, &app->lines[line_top + row], app->scratch[row]);
    }
}
