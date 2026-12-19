/*
 * Rows: one app or file per line, name|path|args|description with an optional fifth
 * field of flag letters (t = passed the launch test on this device).
 * Favorites and recent apps are small files of such rows.
 */

#include "home.h"

/* ------------------------------------------------------------ one row */

static void line_chomp(char* line) {
    size_t n = strlen(line);
    while(n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = '\0';
}

// Flags are a few lowercase letters, or nothing
static bool flags_valid(const char* text) {
    size_t n = 0;
    for(; text[n]; n++) {
        if(text[n] < 'a' || text[n] > 'z') return false;
    }
    return n < FLAGS_LEN;
}

// Moves a trailing |flags field out of the description
static void row_take_flags(char* desc, Row* row) {
    char* bar = strrchr(desc, '|');
    if(!bar || !flags_valid(bar + 1)) return;
    *bar = '\0';
    strlcpy(row->flags, bar + 1, FLAGS_LEN);
}

// Splits a line in place. Returns false for empty and comment lines.
bool row_parse(char* line, Row* row) {
    line_chomp(line);
    if(line[0] == '\0' || line[0] == '#') return false;
    char* fields[4] = {line, NULL, NULL, NULL};
    int f = 1;
    for(char* p = line; *p && f < 4; p++) {
        if(*p == '|') {
            *p = '\0';
            fields[f++] = p + 1;
        }
    }
    if(!fields[1] || strlen(fields[1]) >= PATH_LEN ||
       (fields[2] && strlen(fields[2]) >= ARGS_LEN)) {
        return false; // never open a truncated path
    }
    memset(row, 0, sizeof(Row));
    strlcpy(row->name, fields[0], NAME_LEN);
    if(fields[1]) strlcpy(row->path, fields[1], PATH_LEN);
    if(fields[2]) strlcpy(row->args, fields[2], ARGS_LEN);
    if(fields[3]) {
        row_take_flags(fields[3], row);
        strlcpy(row->desc, fields[3], DESC_LEN);
    }
    return true;
}

bool row_is_sep(const Row* row) {
    return strcmp(row->path, PATH_SEP) == 0;
}

bool row_has_flag(const Row* row, char flag) {
    return strchr(row->flags, flag) != NULL;
}

bool row_same_target(const Row* a, const Row* b) {
    return strcmp(a->path, b->path) == 0 && strcmp(a->args, b->args) == 0;
}

void row_set(Row* row, const char* name, const char* path, const char* desc) {
    memset(row, 0, sizeof(Row));
    strlcpy(row->name, name, NAME_LEN);
    if(row->name[0] == '#') row->name[0] = '_';
    strlcpy(row->path, path, PATH_LEN);
    strlcpy(row->desc, desc, DESC_LEN);
}

// Four fields as before; the fifth is written only when the row has flags
bool row_write(File* file, const Row* row) {
    FuriString* out =
        furi_string_alloc_printf("%s|%s|%s|%s", row->name, row->path, row->args, row->desc);
    if(row->flags[0]) furi_string_cat_printf(out, "|%s", row->flags);
    furi_string_push_back(out, '\n');
    size_t size = furi_string_size(out);
    bool ok = storage_file_write(file, furi_string_get_cstr(out), size) == size;
    furi_string_free(out);
    return ok;
}

/* ------------------------------------------------------------ row files */

// Missing lists are empty. Never overwrite a list after a failed read.
// Recover a complete draft if power failed during replacement.
size_t rows_load(Storage* storage, const char* path, Row* rows, size_t max) {
    char draft[PATH_LEN];
    snprintf(draft, sizeof(draft), "%s.new", path);
    if(!storage_file_exists(storage, path) && storage_file_exists(storage, draft) &&
       storage_common_rename_safe(storage, draft, path) != FSE_OK) {
        return SIZE_MAX;
    }
    size_t n = 0;
    File* file = storage_file_alloc(storage);
    if(storage_file_open(file, path, FSAM_READ, FSOM_OPEN_EXISTING)) {
        char* line = malloc(ROW_LINE);
        size_t len = 0;
        char buf[64];
        size_t got;
        while(n < max && (got = storage_file_read(file, buf, sizeof(buf))) > 0) {
            for(size_t i = 0; i < got && n < max; i++) {
                if(buf[i] != '\n') {
                    if(len < ROW_LINE - 1) line[len++] = buf[i];
                    continue;
                }
                line[len] = '\0';
                len = 0;
                if(row_parse(line, &rows[n])) n++;
            }
        }
        line[len] = '\0';
        if(n < max && len && row_parse(line, &rows[n])) n++;
        if(storage_file_get_error(file) != FSE_OK) n = SIZE_MAX;
        free(line);
    } else if(storage_file_get_error(file) != FSE_NOT_EXIST) {
        n = SIZE_MAX;
    }
    storage_file_close(file);
    storage_file_free(file);
    return n;
}

bool rows_save(Storage* storage, const char* path, const Row* rows, size_t n) {
    if(!storage_simply_mkdir(storage, HOME_DIR)) return false;
    File* file = storage_file_alloc(storage);
    char draft[PATH_LEN];
    snprintf(draft, sizeof(draft), "%s.new", path);
    bool ok = storage_file_open(file, draft, FSAM_WRITE, FSOM_CREATE_ALWAYS);
    for(size_t i = 0; ok && i < n; i++) ok = row_write(file, &rows[i]);
    ok = storage_file_close(file) && ok;
    storage_file_free(file);
    if(!ok) {
        storage_simply_remove(storage, draft);
    } else {
        ok = storage_common_rename(storage, draft, path) == FSE_OK;
    }
    if(!ok) FURI_LOG_E(TAG, "Cannot write %s", path);
    return ok;
}

/* ------------------------------------------------------------ recent and favorites */

// Newest first, no doubles, at most RECENT_MAX
bool recent_add(Storage* storage, const Row* row) {
    Row* rows = malloc(sizeof(Row) * (RECENT_MAX + 1));
    size_t n = rows_load(storage, RECENT_FILE, rows + 1, RECENT_MAX);
    if(n == SIZE_MAX) {
        free(rows);
        return false;
    }
    rows[0] = *row;
    size_t out = 1;
    for(size_t i = 1; i <= n && out < RECENT_MAX; i++) {
        if(!row_same_target(&rows[i], row)) rows[out++] = rows[i];
    }
    bool ok = rows_save(storage, RECENT_FILE, rows, out);
    free(rows);
    return ok;
}

// Drops every row with the same target. Returns how many rows are left.
static size_t rows_remove_target(Row* rows, size_t n, const Row* row) {
    size_t out = 0;
    for(size_t i = 0; i < n; i++) {
        if(!row_same_target(&rows[i], row)) rows[out++] = rows[i];
    }
    return out;
}

static FavResult favorite_change(Storage* storage, const Row* row, bool toggle) {
    Row* rows = malloc(sizeof(Row) * (FAV_MAX + 1));
    size_t n = rows_load(storage, FAV_FILE, rows, FAV_MAX);
    if(n == SIZE_MAX) {
        free(rows);
        return FavFailed;
    }
    size_t kept = rows_remove_target(rows, n, row);
    FavResult result;
    if(kept < n) {
        result = toggle ? FavRemoved : FavExists;
    } else if(kept < FAV_MAX) {
        rows[kept++] = *row;
        result = FavAdded;
    } else {
        result = FavFull;
    }
    if(result == FavAdded || result == FavRemoved) {
        if(!rows_save(storage, FAV_FILE, rows, kept)) result = FavFailed;
    }
    free(rows);
    return result;
}

// Pin the row, or unpin it when it is pinned already
FavResult favorite_toggle(Storage* storage, const Row* row) {
    return favorite_change(storage, row, true);
}

// Pin the row; a row that is pinned already stays
FavResult favorite_add(Storage* storage, const Row* row) {
    return favorite_change(storage, row, false);
}
