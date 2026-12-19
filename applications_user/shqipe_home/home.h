/*
 * SHQIPE Home: shared types and the functions each module offers to the others.
 *
 *   shqipe_home.c  entry point, event loop, buttons, launching
 *   launch.c       tile selection, file openers and return navigation
 *   rows.c         the row format, favorites and recent apps
 *   list.c         line index of a row file, visible window, A-Z rail
 *   catalog.c      tiles, group counts, opening a list
 *   things.c       My Things: the owner's saved files, found by a worker thread
 *   daily.c        clock, battery and the daily card (date, card space, backup age, tip)
 *   draw.c         everything on the screen
 *
 * Threads: the app thread owns Home.s and is the only one that touches the card for the
 * lists. It copies Home.s into Home.view under the mutex; the draw callback (GUI thread)
 * reads only Home.view, so the GUI never waits for the card. Workers keep their results
 * in their own job struct until the app thread has joined them.
 */
#pragma once

#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <gui/icon_animation.h>
#include <input/input.h>
#include <storage/storage.h>

#define TAG "ShqipeHome"

#define HOME_DIR      EXT_PATH("apps_data/shqipe_home")
#define CATALOG_DIR   HOME_DIR "/catalog"
#define GROUPS_FILE   CATALOG_DIR "/groups.txt"
#define FAV_FILE      HOME_DIR "/favorites.txt"
#define RECENT_FILE   HOME_DIR "/recent.txt"
#define VIEW_FILE     HOME_DIR "/.favorites_view.txt"
#define THINGS_FILE   HOME_DIR "/my_things.txt"
#define THINGS_DRAFT  HOME_DIR "/.my_things.new"
#define BACKUP_FILE   HOME_DIR "/last_backup.txt"
#define TIPS_FILE     HOME_DIR "/tips.txt"
#define AUTOSTART_OFF HOME_DIR "/autostart_off"
#define HOME_PATH     EXT_PATH("apps/Main/shqipe_home.fap")

#define TILE_COUNT   12
#define TILE_FAV     0
#define TILE_ALL     11
#define GRID_COLS    6 // 2 rows of 6 tiles; numbers match brand/gen/mockups.py
#define LIST_ROWS    4
#define NAME_LEN     40
#define PATH_LEN     128
#define ARGS_LEN     128
#define DESC_LEN     128
#define FLAGS_LEN    8
#define ROW_LINE     (NAME_LEN + PATH_LEN + ARGS_LEN + DESC_LEN + FLAGS_LEN + 8)
#define FAV_MAX      24
#define RECENT_MAX   5
#define THING_KINDS  5
#define THINGS_EACH  40 // files listed in My Things per protocol, so none hides the others
#define TIP_LEN      42
#define RAIL_LETTERS 27 // '#' for digits and symbols, then A to Z
#define RAIL_NONE    0xFFFF

#define TICK_MS       250
#define TOAST_MS      1500
#define OVERLAY_MS    700
#define HINT_MS       2500
#define DAILY_TICKS   20 // the grid footer changes every 5 s
#define FLAG_TESTED   't' // fifth row field: passed the launch test on this device
#define PATH_SEP      "@sep"
#define PATH_PIN      "@pin"
#define PATH_THINGS   "@things"
#define PATH_AUTOSTART "@autostart"

typedef struct {
    const char* key;
    const char* title;
    const Icon* icon;
} Tile;

// One line of a row file: name|path|args|description, and an optional |flags
typedef struct {
    char name[NAME_LEN];
    char path[PATH_LEN];
    char args[ARGS_LEN];
    char desc[DESC_LEN];
    char flags[FLAGS_LEN];
} Row;

typedef enum {
    ScreenGrid,
    ScreenList,
} Screen;

typedef enum {
    ListCatalog, // one group of the catalog
    ListFavorites, // My Things, favorites, "Pin a file", recent apps
    ListAllApps, // all.txt, with the A-Z rail on Left and Right
    ListThings, // the owner's saved files
} ListKind;

typedef enum {
    ListReady,
    ListError, // Back leaves an unreadable or incomplete list
    ListLoading, // the index of a long file is being built
    ListScanning, // the My Things worker is reading the folders
} ListPhase;

typedef enum {
    BackupUnread, // not looked at yet, or the card could not be read
    BackupNever, // no stamp file
    BackupDated,
    BackupUnclear, // a stamp file with something else than YYYY-MM-DD in it
} BackupState;

// What the daily worker reads from the card
typedef struct {
    BackupState backup;
    uint16_t backup_year;
    uint8_t backup_month;
    uint8_t backup_day;
    uint32_t sd_free_mb; // 0 = not known
    char tip[TIP_LEN + 1]; // empty = no tip today
} Daily;

// Everything the screen shows. The draw callback gets a copy of it.
typedef struct {
    Screen screen;
    uint8_t tile;
    uint16_t tile_count[TILE_COUNT];
    bool catalog_ok;

    ListKind kind;
    ListPhase phase;
    size_t sel;
    size_t top;
    size_t count;
    char row_names[LIST_ROWS][NAME_LEN];
    bool row_sep[LIST_ROWS];
    bool row_tested[LIST_ROWS];
    Row current; // selected row in full
    size_t fav_count; // pinned rows in the Favorites list (they follow the My Things row)
    uint16_t scan_found; // files found so far by a running My Things scan
    bool autostart_on;
    char overlay; // rail letter shown over All Apps, 0 = none
    const char* hint; // footer hint of a list, NULL = show the description

    DateTime now;
    uint8_t battery;
    bool charging;
    bool bt_on;
    Daily daily;

    char toast[40];
    bool toast_on;
    uint32_t ticks;
    uint32_t idle_ticks; // on the grid, since the last key: moves the daily card along
    size_t marquee;
} HomeState;

// Line index of the open row file (app thread only)
typedef struct {
    uint32_t* offsets; // start of every row line
    size_t cap;
    uint16_t letter_row[RAIL_LETTERS]; // first row of each initial, RAIL_NONE = no such row
    char file[PATH_LEN];
    char line[ROW_LINE]; // scratch for one line, kept off the 4 KiB stack
    Row row; // scratch for one row
} ListIndex;

typedef struct ThingsScan ThingsScan;
typedef struct DailyJob DailyJob;

typedef struct {
    HomeState s; // app thread
    HomeState view; // draw callback, guarded by mutex
    IconAnimation* anim; // selected tile, guarded by mutex
    uint8_t anim_tile;
    FuriMutex* mutex;

    FuriMessageQueue* input_queue;
    ViewPort* view_port;
    Gui* gui;
    Storage* storage;

    ListIndex list;
    ThingsScan* things; // running My Things scan, NULL = none
    DailyJob* daily_job; // running daily worker, NULL = none
    uint8_t daily_day; // day of month the daily card was read for

    uint32_t next_tick;
    uint32_t toast_until;
    uint32_t overlay_until;
    uint32_t hint_until;
    uint8_t repeat_run; // Up/Down repeats in a row: holding scrolls faster
    InputKey held_key; // a hold that already did its job: its repeats are dropped
    bool held;
    bool running;
} Home;

/* ---- shqipe_home.c */
void home_publish(Home* app);
void home_toast(Home* app, const char* text);

/* ---- launch.c */
void grid_select(Home* app, uint8_t tile);
void launch_row(Home* app, const Row* row);
const char* app_for_file(const char* path);
bool parse_return_args(const char* args, uint8_t* tile, size_t* sel, bool* things);

/* ---- rows.c */
typedef enum {
    FavAdded,
    FavRemoved,
    FavFull,
    FavExists,
    FavFailed, // the card did not take the new file
} FavResult;

bool row_parse(char* line, Row* row);
bool row_is_sep(const Row* row);
bool row_has_flag(const Row* row, char flag);
bool row_same_target(const Row* a, const Row* b);
void row_set(Row* row, const char* name, const char* path, const char* desc);
bool row_write(File* file, const Row* row);
size_t rows_load(Storage* storage, const char* path, Row* rows, size_t max);
bool rows_save(Storage* storage, const char* path, const Row* rows, size_t n);
bool recent_add(Storage* storage, const Row* row);
FavResult favorite_toggle(Storage* storage, const Row* row);
FavResult favorite_add(Storage* storage, const Row* row);

/* ---- list.c */
void list_reset(Home* app);
void list_free(Home* app);
bool list_open(Home* app, const char* path, size_t sel);
void list_select(Home* app, size_t sel, int step, bool wrap);
void list_move(Home* app, int delta);
bool list_jump_letter(Home* app, int dir);

/* ---- catalog.c */
extern const Tile tiles[TILE_COUNT];
void catalog_load_counts(Home* app);
void catalog_open_tile(Home* app, uint8_t tile, size_t sel);
const char* list_title(const HomeState* s);

/* ---- things.c */
typedef struct {
    const char* title;
    const char* dir;
    const char* ext;
    const char* app;
} ThingKind;

extern const ThingKind thing_kinds[THING_KINDS];
void things_open(Home* app, size_t sel);
void things_rescan(Home* app);
void things_poll(Home* app);
void things_stop(Home* app);

/* ---- daily.c */
void status_update(Home* app);
const char* banner_today(const DateTime* d);
void daily_start(Home* app);
void daily_poll(Home* app);
void daily_stop(Home* app);
void daily_date_text(const DateTime* now, char* out, size_t size);
bool daily_free_text(const Daily* daily, char* out, size_t size);
bool daily_backup_text(const Daily* daily, const DateTime* now, char* out, size_t size);

/* ---- draw.c */
void home_draw(Canvas* canvas, void* context);
