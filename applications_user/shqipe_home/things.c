/*
 * My Things: the owner's own saved files of every protocol, each opening in its app.
 *
 * A worker thread walks the five protocol folders (their own files and two levels of
 * subfolders, without the large downloaded packs), sorts each protocol by file name and
 * writes a normal row file, my_things.txt, that the list code then shows. The list is
 * read again from that file every time; a new scan runs when the file is missing or
 * when the owner holds Right.
 *
 * Each protocol lists at most THINGS_EACH files (the first it meets, then sorted), so
 * many remotes cannot push the cards and keys out. A protocol that was cut ends with
 * the heading "more files not shown".
 */

#include "home.h"

#define THINGS_DEPTH    2 // subfolder levels below a protocol folder
#define THING_NAME_BUF  128 // a longer name cannot be passed to an app anyway (ARGS_LEN)
#define THINGS_STACK    (3 * 1024)

const ThingKind thing_kinds[THING_KINDS] = {
    {"Infrared", EXT_PATH("infrared"), ".ir", EXT_PATH("apps/Infrared/infrared.fap")},
    {"Sub-GHz", EXT_PATH("subghz"), ".sub", EXT_PATH("apps/Sub-GHz/subghz.fap")},
    {"NFC", EXT_PATH("nfc"), ".nfc", EXT_PATH("apps/NFC/nfc.fap")},
    {"RFID", EXT_PATH("lfrfid"), ".rfid", EXT_PATH("apps/RFID/lfrfid.fap")},
    {"iButton", EXT_PATH("ibutton"), ".ibtn", EXT_PATH("apps/iButton/ibutton.fap")},
};

// Downloaded packs and firmware data, never the owner's own files
static const char* const skipped_folders[] = {"IRDB", "UberGuidoZ", "Amiibo", "assets", "Remotes"};

struct ThingsScan {
    Storage* storage;
    FuriThread* thread;
    volatile bool cancel; // set by the app thread
    volatile bool done; // set by the worker as its last step
    volatile uint16_t found;
    bool ok; // read by the app thread after the join

    // worker only
    File* out;
    FuriString* path; // folder being read
    FuriString* line;
    char** files; // paths below the protocol folder, for one protocol at a time
    size_t file_count;
    bool cut; // this protocol has more files than THINGS_EACH
};

/* ------------------------------------------------------------ worker: finding */

static bool folder_skipped(const char* name) {
    if(name[0] == '.') return true;
    for(size_t i = 0; i < COUNT_OF(skipped_folders); i++) {
        if(strcasecmp(name, skipped_folders[i]) == 0) return true;
    }
    return false;
}

static bool name_has_ext(const char* name, const char* ext) {
    size_t n = strlen(name);
    size_t e = strlen(ext);
    return n > e && strcasecmp(name + n - e, ext) == 0;
}

// Keeps path/name, relative to the protocol folder. Past the cap it only notes that.
static void things_keep(ThingsScan* scan, const ThingKind* kind, const char* name) {
    size_t base = furi_string_size(scan->path);
    if(base + 1 + strlen(name) >= ARGS_LEN) return; // would not fit in a row
    if(scan->file_count >= THINGS_EACH) {
        scan->cut = true;
        return;
    }
    furi_string_cat_printf(scan->path, "/%s", name);
    const char* below = furi_string_get_cstr(scan->path) + strlen(kind->dir) + 1;
    scan->files[scan->file_count++] = strdup(below);
    furi_string_left(scan->path, base);
    scan->found = scan->found + 1;
}

static void things_walk(ThingsScan* scan, const ThingKind* kind, uint8_t depth);

static void
    things_enter(ThingsScan* scan, const ThingKind* kind, const char* name, uint8_t depth) {
    size_t base = furi_string_size(scan->path);
    furi_string_cat_printf(scan->path, "/%s", name);
    things_walk(scan, kind, depth);
    furi_string_left(scan->path, base);
}

// Reads the folder in scan->path; at most THINGS_DEPTH levels of subfolders
static void things_walk(ThingsScan* scan, const ThingKind* kind, uint8_t depth) {
    File* dir = storage_file_alloc(scan->storage);
    if(storage_dir_open(dir, furi_string_get_cstr(scan->path))) {
        FileInfo info;
        char name[THING_NAME_BUF];
        while(!scan->cancel && !scan->cut &&
              storage_dir_read(dir, &info, name, sizeof(name))) {
            if(name[0] == '.' || strlen(name) >= sizeof(name) - 1) continue;
            if(file_info_is_dir(&info)) {
                if(depth < THINGS_DEPTH && !folder_skipped(name)) {
                    things_enter(scan, kind, name, depth + 1);
                }
            } else if(name_has_ext(name, kind->ext)) {
                things_keep(scan, kind, name);
            }
        }
    }
    storage_dir_close(dir);
    storage_file_free(dir);
}

/* ------------------------------------------------------------ worker: writing */

static const char* file_part(const char* rel) {
    const char* slash = strrchr(rel, '/');
    return slash ? slash + 1 : rel;
}

// By file name, then by folder
static int things_compare(const void* a, const void* b) {
    const char* x = *(const char* const*)a;
    const char* y = *(const char* const*)b;
    int c = strcasecmp(file_part(x), file_part(y));
    return c ? c : strcasecmp(x, y);
}

static bool things_write_line(ThingsScan* scan) {
    furi_string_push_back(scan->line, '\n');
    size_t size = furi_string_size(scan->line);
    return storage_file_write(scan->out, furi_string_get_cstr(scan->line), size) == size;
}

static bool things_write_heading(ThingsScan* scan, const char* text) {
    furi_string_printf(scan->line, "%s|" PATH_SEP "||", text);
    return things_write_line(scan);
}

// name = file name without extension, args = the file, description = protocol and folder
static bool things_write_file(ThingsScan* scan, const ThingKind* kind, const char* rel) {
    const char* file = file_part(rel);
    size_t stem = strlen(file) - strlen(kind->ext);
    if(stem > NAME_LEN - 1) stem = NAME_LEN - 1;
    size_t folder = file > rel ? (size_t)(file - rel) - 1 : 0;
    // a name that starts with '#' would read back as a comment line
    furi_string_printf(
        scan->line,
        "%s%.*s|%s|%s/%s|%s",
        file[0] == '#' ? " " : "",
        (int)stem,
        file,
        kind->app,
        kind->dir,
        rel,
        kind->title);
    if(folder) furi_string_cat_printf(scan->line, ": %.*s", (int)folder, rel);
    return things_write_line(scan);
}

// One protocol: find, sort, write under its heading. Frees what it found.
static bool things_scan_kind(ThingsScan* scan, const ThingKind* kind) {
    scan->file_count = 0;
    scan->cut = false;
    furi_string_set_str(scan->path, kind->dir);
    things_walk(scan, kind, 0);
    bool ok = true;
    if(scan->file_count && !scan->cancel) {
        qsort(scan->files, scan->file_count, sizeof(char*), things_compare);
        ok = things_write_heading(scan, kind->title);
    }
    for(size_t i = 0; i < scan->file_count; i++) {
        if(ok && !scan->cancel) ok = things_write_file(scan, kind, scan->files[i]);
        free(scan->files[i]);
    }
    scan->file_count = 0;
    if(ok && scan->cut && !scan->cancel) ok = things_write_heading(scan, "more files not shown");
    return ok;
}

// Writes a draft and puts it in place only when it is whole
static bool things_scan_all(ThingsScan* scan) {
    bool ok = storage_simply_mkdir(scan->storage, HOME_DIR);
    scan->out = storage_file_alloc(scan->storage);
    ok = ok && storage_file_open(scan->out, THINGS_DRAFT, FSAM_WRITE, FSOM_CREATE_ALWAYS);
    if(ok) {
        furi_string_set_str(scan->line, "# My Things, written by Home. Hold Right to scan again.");
        ok = things_write_line(scan);
    }
    for(size_t k = 0; ok && k < THING_KINDS && !scan->cancel; k++) {
        ok = things_scan_kind(scan, &thing_kinds[k]);
    }
    ok = storage_file_close(scan->out) && ok;
    storage_file_free(scan->out);
    if(ok && !scan->cancel) {
        return storage_common_rename(scan->storage, THINGS_DRAFT, THINGS_FILE) == FSE_OK;
    }
    storage_simply_remove(scan->storage, THINGS_DRAFT);
    return false;
}

static int32_t things_worker(void* context) {
    ThingsScan* scan = context;
    scan->path = furi_string_alloc();
    scan->line = furi_string_alloc();
    scan->files = malloc(sizeof(char*) * THINGS_EACH);
    scan->ok = things_scan_all(scan);
    free(scan->files);
    furi_string_free(scan->line);
    furi_string_free(scan->path);
    scan->done = true;
    return 0;
}

/* ------------------------------------------------------------ app thread */

// Waits for the worker and frees it. True when it wrote a whole list.
static bool things_join(Home* app) {
    ThingsScan* scan = app->things;
    furi_thread_join(scan->thread);
    furi_thread_free(scan->thread);
    bool ok = scan->ok;
    free(scan);
    app->things = NULL;
    return ok;
}

// Cancel a running scan and wait for it (Back, and leaving Home)
void things_stop(Home* app) {
    if(!app->things) return;
    app->things->cancel = true;
    things_join(app);
}

// Start the worker and show "Scanning..." until things_poll sees it finish
void things_rescan(Home* app) {
    HomeState* s = &app->s;
    if(app->things) return;
    list_reset(app);
    s->phase = ListScanning;
    s->scan_found = 0;
    ThingsScan* scan = malloc(sizeof(ThingsScan));
    memset(scan, 0, sizeof(ThingsScan));
    scan->storage = app->storage;
    scan->thread = furi_thread_alloc_ex("ShqipeHomeThings", THINGS_STACK, things_worker, scan);
    furi_thread_set_priority(scan->thread, FuriThreadPriorityLow);
    app->things = scan;
    furi_thread_start(scan->thread);
}

// The saved list when there is one, a first scan when there is none
void things_open(Home* app, size_t sel) {
    HomeState* s = &app->s;
    s->tile = TILE_FAV;
    s->kind = ListThings;
    s->screen = ScreenList;
    s->overlay = '\0';
    if(storage_file_exists(app->storage, THINGS_FILE)) {
        list_open(app, THINGS_FILE, sel);
    } else {
        things_rescan(app);
    }
}

// Called from the event loop: progress of a running scan, and its result
void things_poll(Home* app) {
    HomeState* s = &app->s;
    if(!app->things) return;
    s->scan_found = app->things->found;
    if(!app->things->done) return;
    bool ok = things_join(app);
    if(s->screen != ScreenList || s->kind != ListThings) return;
    s->phase = ListReady;
    if(ok) {
        list_open(app, THINGS_FILE, 0);
    } else {
        s->phase = ListError;
        home_toast(app, "Scan failed: card error");
    }
}
