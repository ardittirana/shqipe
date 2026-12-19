/*
 * The list on screen: a row file indexed by line offset, never loaded whole.
 * Opening a file builds the offsets and, in the same pass, the A-Z rail (the first
 * row of every initial). Moving reads only the rows that are visible.
 * App thread only; nothing here holds the mutex.
 */

#include "home.h"

#define INDEX_CHUNK 512 // bytes per read while indexing, on the heap

/* ------------------------------------------------------------ rail */

// 0 for digits and symbols, 1..26 for A..Z in either case
static uint8_t rail_bucket(char c) {
    if(c >= 'a' && c <= 'z') return (uint8_t)(c - 'a' + 1);
    if(c >= 'A' && c <= 'Z') return (uint8_t)(c - 'A' + 1);
    return 0;
}

static char rail_letter(uint8_t bucket) {
    return bucket ? (char)('A' + bucket - 1) : '#';
}

static void rail_note(ListIndex* list, char first, size_t row) {
    uint8_t bucket = rail_bucket(first);
    if(list->letter_row[bucket] == RAIL_NONE && row < RAIL_NONE) {
        list->letter_row[bucket] = (uint16_t)row;
    }
}

/* ------------------------------------------------------------ index */

static void window_clear(HomeState* s) {
    memset(s->row_names, 0, sizeof(s->row_names));
    memset(s->row_sep, 0, sizeof(s->row_sep));
    memset(s->row_tested, 0, sizeof(s->row_tested));
    memset(&s->current, 0, sizeof(Row));
    s->marquee = 0;
}

void list_reset(Home* app) {
    app->s.count = 0;
    app->s.sel = 0;
    app->s.top = 0;
    window_clear(&app->s);
    for(size_t i = 0; i < RAIL_LETTERS; i++) app->list.letter_row[i] = RAIL_NONE;
}

void list_free(Home* app) {
    free(app->list.offsets);
    app->list.offsets = NULL;
    app->list.cap = 0;
    list_reset(app);
}

static void index_push(Home* app, uint32_t offset) {
    ListIndex* list = &app->list;
    if(app->s.count == list->cap) {
        size_t cap = list->cap ? list->cap * 2 : 64;
        list->offsets = realloc(list->offsets, cap * sizeof(uint32_t)); //-V701
        list->cap = cap;
    }
    list->offsets[app->s.count++] = offset;
}

typedef struct {
    uint32_t pos; // offset of the next byte
    uint32_t line_start;
    char first; // first character of the line, 0 = nothing on it yet
} IndexScan;

// A line with text that is not a comment becomes a row
static void index_end_line(Home* app, IndexScan* scan) {
    if(scan->first && scan->first != '#') {
        rail_note(&app->list, scan->first, app->s.count);
        index_push(app, scan->line_start);
    }
    scan->first = '\0';
    scan->line_start = scan->pos + 1;
}

static void index_feed(Home* app, IndexScan* scan, const uint8_t* buf, size_t got) {
    for(size_t i = 0; i < got; i++, scan->pos++) {
        char c = (char)buf[i];
        if(c == '\n') {
            index_end_line(app, scan);
        } else if(c != '\r' && !scan->first) {
            scan->first = c ? c : ' ';
        }
    }
}

// Index every non-empty, non-comment line of a row file, chunk by chunk
static bool index_build(Home* app, const char* path) {
    list_reset(app);
    strlcpy(app->list.file, path, PATH_LEN);
    File* file = storage_file_alloc(app->storage);
    bool ok = storage_file_open(file, path, FSAM_READ, FSOM_OPEN_EXISTING);
    if(ok) {
        uint8_t* buf = malloc(INDEX_CHUNK);
        IndexScan scan = {0};
        size_t got;
        while((got = storage_file_read(file, buf, INDEX_CHUNK)) > 0) {
            index_feed(app, &scan, buf, got);
        }
        index_end_line(app, &scan);
        ok = storage_file_get_error(file) == FSE_OK;
        free(buf);
    }
    storage_file_close(file);
    storage_file_free(file);
    if(!ok) FURI_LOG_W(TAG, "Cannot read all of %s", path);
    return ok;
}

/* ------------------------------------------------------------ visible window */

// Reads one row through the scratch line of the index
static bool list_read_row(Home* app, File* file, size_t index, Row* row) {
    ListIndex* list = &app->list;
    if(index >= app->s.count) return false;
    if(!storage_file_seek(file, list->offsets[index], true)) return false;
    size_t got = storage_file_read(file, list->line, ROW_LINE - 1);
    list->line[got] = '\0';
    char* nl = strchr(list->line, '\n');
    if(nl) *nl = '\0';
    return got > 0 && row_parse(list->line, row);
}

static void window_put(HomeState* s, size_t r, const Row* row) {
    strlcpy(s->row_names[r], row->name, NAME_LEN);
    s->row_sep[r] = row_is_sep(row);
    s->row_tested[r] = row_has_flag(row, FLAG_TESTED);
}

static void window_clamp(HomeState* s) {
    if(s->sel < s->top) s->top = s->sel;
    if(s->sel >= s->top + LIST_ROWS) s->top = s->sel - LIST_ROWS + 1;
}

// One screen of rows, and the selected one in full
static void window_read(Home* app, File* file) {
    HomeState* s = &app->s;
    Row* row = &app->list.row;
    window_clamp(s);
    window_clear(s);
    for(size_t r = 0; r < LIST_ROWS && s->top + r < s->count; r++) {
        if(!list_read_row(app, file, s->top + r, row)) continue;
        window_put(s, r, row);
        if(s->top + r == s->sel) s->current = *row;
    }
}

// A heading right above the selected top row stays in view
static void window_keep_heading(Home* app, File* file) {
    HomeState* s = &app->s;
    Row* row = &app->list.row;
    if(s->top != s->sel || s->top == 0) return;
    if(!list_read_row(app, file, s->top - 1, row) || !row_is_sep(row)) return;
    s->top--;
    memmove(s->row_names[1], s->row_names[0], sizeof(s->row_names[0]) * (LIST_ROWS - 1));
    memmove(&s->row_sep[1], &s->row_sep[0], sizeof(s->row_sep[0]) * (LIST_ROWS - 1));
    memmove(&s->row_tested[1], &s->row_tested[0], sizeof(s->row_tested[0]) * (LIST_ROWS - 1));
    window_put(s, 0, row);
}

// The row after sel in the direction of travel; at an end it wraps or turns round
static size_t list_neighbour(const HomeState* s, size_t sel, int* step, bool wrap) {
    if(*step > 0) {
        if(sel + 1 < s->count) return sel + 1;
        if(wrap) return 0;
        *step = -1;
        return sel ? sel - 1 : 0;
    }
    if(sel > 0) return sel - 1;
    if(wrap) return s->count - 1;
    *step = 1;
    return s->count > 1 ? 1 : 0;
}

// Select a row, stepping off separators, with the file opened once
void list_select(Home* app, size_t sel, int step, bool wrap) {
    HomeState* s = &app->s;
    if(s->count == 0) return;
    s->sel = sel < s->count ? sel : s->count - 1;
    File* file = storage_file_alloc(app->storage);
    if(storage_file_open(file, app->list.file, FSAM_READ, FSOM_OPEN_EXISTING)) {
        for(size_t guard = 0; guard < 2 * s->count; guard++) {
            window_read(app, file);
            if(!s->row_sep[s->sel - s->top]) break;
            s->sel = list_neighbour(s, s->sel, &step, wrap);
        }
        if(!s->current.path[0] || row_is_sep(&s->current)) {
            list_reset(app);
            s->phase = ListError;
        } else {
            window_keep_heading(app, file);
        }
    } else {
        list_reset(app);
        s->phase = ListError;
    }
    storage_file_close(file);
    storage_file_free(file);
}

// Where a move of delta rows ends: single steps wrap, longer ones stop at the ends
static size_t list_target(const HomeState* s, int delta) {
    size_t moves = (size_t)(delta > 0 ? delta : -delta);
    if(delta > 0) {
        if(s->sel + 1 >= s->count) return moves == 1 ? 0 : s->sel;
        return s->sel + moves < s->count ? s->sel + moves : s->count - 1;
    }
    if(s->sel == 0) return moves == 1 ? s->count - 1 : 0;
    return s->sel > moves ? s->sel - moves : 0;
}

void list_move(Home* app, int delta) {
    HomeState* s = &app->s;
    if(s->count == 0 || delta == 0) return;
    size_t sel = list_target(s, delta);
    if(sel == s->sel) return;
    bool single = delta == 1 || delta == -1;
    list_select(app, sel, delta > 0 ? 1 : -1, single);
}

// Index a file and show it with a row selected. False when the card gave no clean read.
bool list_open(Home* app, const char* path, size_t sel) {
    HomeState* s = &app->s;
    s->screen = ScreenList;
    s->phase = ListLoading;
    s->overlay = '\0';
    list_reset(app);
    if(s->kind == ListAllApps) home_publish(app); // the long file: say so while indexing
    bool ok = index_build(app, path);
    if(!ok) {
        list_reset(app);
        s->phase = ListError;
        return false;
    }
    s->phase = ListReady;
    list_select(app, sel < s->count ? sel : 0, 1, true);
    return s->phase == ListReady;
}

/* ------------------------------------------------------------ A-Z jump */

// Go to the first row of the previous (dir -1) or next (dir 1) initial that has rows
bool list_jump_letter(Home* app, int dir) {
    HomeState* s = &app->s;
    if(s->count == 0) return false;
    int cur = rail_bucket(s->current.name[0]);
    for(int n = 1; n <= RAIL_LETTERS; n++) {
        uint8_t bucket = (uint8_t)((cur + RAIL_LETTERS + dir * n) % RAIL_LETTERS);
        uint16_t row = app->list.letter_row[bucket];
        if(row == RAIL_NONE) continue;
        size_t last_top = s->count > LIST_ROWS ? s->count - LIST_ROWS : 0;
        s->top = row < last_top ? row : last_top; // the letter's first apps fill the screen
        list_select(app, row, 1, false);
        s->overlay = rail_letter(bucket);
        return true;
    }
    return false;
}
