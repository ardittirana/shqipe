#include "guide.h"

#define METRICS_WAIT_TRIES 50 // x 10 ms
#define FALLBACK_ADVANCE   9 // the widest glyph: lines come out short, never too wide
#define BOOKMARK_LEN       96

// The app thread is the only writer of the state (but for the font metrics), so it
// reads the state unlocked and takes the mutex only to publish a change. File
// reads therefore never hold up the draw callback.
static void guide_lock(Guide* app) {
    furi_mutex_acquire(app->mutex, FuriWaitForever);
}

static void guide_unlock(Guide* app) {
    furi_mutex_release(app->mutex);
}

/* ------------------------------------------------------------ saved position */

// last.txt is one line: <chapter number>|<top line>|<chapter title>
static void bookmark_save(Guide* app, size_t chapter, size_t line) {
    FuriString* text = furi_string_alloc_printf(
        "%u|%u|%s\n", (unsigned)chapter, (unsigned)line, app->chapters[chapter].title);
    storage_simply_mkdir(app->storage, EXT_PATH("apps_data"));
    storage_simply_mkdir(app->storage, GUIDE_DIR);
    File* file = storage_file_alloc(app->storage);
    if(storage_file_open(file, LAST_FILE, FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
        storage_file_write(file, furi_string_get_cstr(text), furi_string_size(text));
    }
    storage_file_close(file);
    storage_file_free(file);
    furi_string_free(text);
}

// The title must still match: after a new pages.txt the number may mean another chapter
static bool bookmark_parse(const Guide* app, char* text, size_t* chapter, size_t* line) {
    unsigned saved_chapter = 0;
    unsigned saved_line = 0;
    if(sscanf(text, "%u|%u|", &saved_chapter, &saved_line) != 2) return false;
    if(saved_chapter >= app->s.chapter_count) return false;
    char* title = strchr(text, '|');
    title = title ? strchr(title + 1, '|') : NULL;
    if(!title) return false;
    title++;
    title[strcspn(title, "\r\n")] = '\0';
    if(strcmp(title, app->chapters[saved_chapter].title) != 0) return false;
    *chapter = saved_chapter;
    *line = saved_line;
    return true;
}

static bool bookmark_load(Guide* app, size_t* chapter, size_t* line) {
    char text[BOOKMARK_LEN];
    size_t got = 0;
    File* file = storage_file_alloc(app->storage);
    if(storage_file_open(file, LAST_FILE, FSAM_READ, FSOM_OPEN_EXISTING)) {
        got = storage_file_read(file, text, sizeof(text) - 1);
    }
    storage_file_close(file);
    storage_file_free(file);
    text[got] = '\0';
    return bookmark_parse(app, text, chapter, line);
}

/* ------------------------------------------------------------ start */

// The wrap needs the glyph widths, and only a draw can fetch them
static void metrics_wait(Guide* app) {
    bool ready = false;
    for(size_t i = 0; i < METRICS_WAIT_TRIES && !ready; i++) {
        view_port_update(app->view_port);
        furi_delay_ms(10);
        guide_lock(app);
        ready = app->s.metrics_ready;
        guide_unlock(app);
    }
    if(ready) return;
    guide_lock(app);
    memset(app->s.advance, FALLBACK_ADVANCE, sizeof(app->s.advance));
    app->s.metrics_ready = true;
    guide_unlock(app);
}

static void guide_load(Guide* app) {
    size_t chapter_count = 0;
    bool file_found = guide_index_chapters(app, &chapter_count);
    guide_lock(app);
    app->s.file_found = file_found;
    app->s.chapter_count = chapter_count;
    guide_unlock(app);

    size_t chapter = 0;
    size_t line = 0;
    bool has_bookmark = chapter_count && bookmark_load(app, &chapter, &line);
    guide_lock(app);
    app->s.has_bookmark = has_bookmark;
    app->s.bookmark_chapter = chapter;
    app->s.bookmark_line = line;
    app->s.screen = chapter_count ? ScreenList : ScreenMissing;
    guide_unlock(app);
}

/* ------------------------------------------------------------ reader */

// Mutex held: the page just read becomes the page on screen
static void reader_publish(Guide* app, size_t line_top) {
    memcpy(app->s.rows, app->scratch, sizeof(app->s.rows));
    app->s.line_top = line_top;
}

static void reader_open(Guide* app, size_t chapter_index, size_t line) {
    const Chapter* chapter = &app->chapters[chapter_index];
    app->file = storage_file_alloc(app->storage);
    if(!storage_file_open(app->file, PAGES_FILE, FSAM_READ, FSOM_OPEN_EXISTING)) {
        storage_file_close(app->file);
        storage_file_free(app->file);
        app->file = NULL;
        guide_lock(app);
        app->s.file_found = false;
        app->s.screen = ScreenMissing;
        guide_unlock(app);
        return;
    }
    size_t line_count = guide_wrap_chapter(app, chapter);
    size_t line_top = MIN(line, guide_max_top(line_count));
    guide_read_page(app, chapter, line_top, line_count);

    guide_lock(app);
    app->s.chapter = chapter_index;
    app->s.line_count = line_count;
    app->s.screen = ScreenReader;
    reader_publish(app, line_top);
    guide_unlock(app);
}

static void reader_scroll(Guide* app, int32_t delta) {
    const GuideState* s = &app->s;
    int32_t wanted = (int32_t)s->line_top + delta;
    int32_t max_top = (int32_t)guide_max_top(s->line_count);
    size_t line_top = (size_t)CLAMP(wanted, max_top, 0);
    if(line_top == s->line_top) return;
    guide_read_page(app, &app->chapters[s->chapter], line_top, s->line_count);
    guide_lock(app);
    reader_publish(app, line_top);
    guide_unlock(app);
}

// Back to the list, on the chapter just read, with the place remembered
static void reader_close(Guide* app) {
    size_t chapter = app->s.chapter;
    size_t line = app->s.line_top;
    storage_file_close(app->file);
    storage_file_free(app->file);
    app->file = NULL;
    bookmark_save(app, chapter, line);

    guide_lock(app);
    GuideState* s = &app->s;
    s->has_bookmark = true;
    s->bookmark_chapter = chapter;
    s->bookmark_line = line;
    s->list_sel = chapter + 1; // row 0 is "Continue"
    s->list_top = s->list_sel >= LIST_ROWS ? s->list_sel - LIST_ROWS + 1 : 0;
    s->screen = ScreenList;
    guide_unlock(app);
}

static void reader_input(Guide* app, const InputEvent* event) {
    switch(event->key) {
    case InputKeyUp:
        reader_scroll(app, -1);
        break;
    case InputKeyDown:
        reader_scroll(app, 1);
        break;
    case InputKeyLeft:
        reader_scroll(app, -PAGE_LINES);
        break;
    case InputKeyRight:
        reader_scroll(app, PAGE_LINES);
        break;
    case InputKeyBack:
        if(event->type == InputTypeShort) reader_close(app);
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------ chapter list */

static void list_move(Guide* app, int32_t step) {
    guide_lock(app);
    GuideState* s = &app->s;
    size_t rows = s->chapter_count + (s->has_bookmark ? 1 : 0);
    s->list_sel = (s->list_sel + rows + step) % rows; // wraps at both ends
    if(s->list_sel < s->list_top) s->list_top = s->list_sel;
    if(s->list_sel >= s->list_top + LIST_ROWS) s->list_top = s->list_sel - LIST_ROWS + 1;
    guide_unlock(app);
}

static void list_open_selected(Guide* app) {
    const GuideState* s = &app->s;
    if(!s->has_bookmark) {
        reader_open(app, s->list_sel, 0);
    } else if(s->list_sel == 0) {
        reader_open(app, s->bookmark_chapter, s->bookmark_line);
    } else {
        reader_open(app, s->list_sel - 1, 0);
    }
}

static void list_input(Guide* app, const InputEvent* event) {
    switch(event->key) {
    case InputKeyUp:
        list_move(app, -1);
        break;
    case InputKeyDown:
        list_move(app, 1);
        break;
    case InputKeyOk:
        if(event->type == InputTypeShort) list_open_selected(app);
        break;
    case InputKeyBack:
        if(event->type == InputTypeShort) app->running = false;
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------ entry */

static void handle_input(Guide* app, const InputEvent* event) {
    if(event->type != InputTypeShort && event->type != InputTypeRepeat) return;
    switch(app->s.screen) {
    case ScreenList:
        list_input(app, event);
        break;
    case ScreenReader:
        reader_input(app, event);
        break;
    default:
        if(event->key == InputKeyBack && event->type == InputTypeShort) app->running = false;
        break;
    }
}

static void input_callback(InputEvent* event, void* context) {
    Guide* app = context;
    furi_message_queue_put(app->input_queue, event, 0);
}

static Guide* guide_alloc(void) {
    Guide* app = malloc(sizeof(Guide));
    memset(app, 0, sizeof(Guide));
    app->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    app->input_queue = furi_message_queue_alloc(8, sizeof(InputEvent));
    app->storage = furi_record_open(RECORD_STORAGE);
    app->running = true;

    app->view_port = view_port_alloc();
    view_port_draw_callback_set(app->view_port, guide_draw_callback, app);
    view_port_input_callback_set(app->view_port, input_callback, app);
    app->gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(app->gui, app->view_port, GuiLayerFullscreen);
    return app;
}

static void guide_free(Guide* app) {
    gui_remove_view_port(app->gui, app->view_port);
    view_port_free(app->view_port);
    furi_record_close(RECORD_GUI);
    if(app->file) {
        storage_file_close(app->file);
        storage_file_free(app->file);
    }
    free(app->lines);
    free(app->chapters);
    furi_record_close(RECORD_STORAGE);
    furi_message_queue_free(app->input_queue);
    furi_mutex_free(app->mutex);
    free(app);
}

int32_t shqipe_guide_app(void* p) {
    UNUSED(p);
    Guide* app = guide_alloc();
    metrics_wait(app);
    guide_load(app);
    view_port_update(app->view_port);

    InputEvent event;
    while(app->running) {
        if(furi_message_queue_get(app->input_queue, &event, FuriWaitForever) != FuriStatusOk) {
            continue;
        }
        handle_input(app, &event);
        view_port_update(app->view_port);
    }

    guide_free(app);
    return 0;
}
