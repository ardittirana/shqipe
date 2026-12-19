/*
 * The catalog made on the laptop by `python3 -m tools.catalog catalog`:
 *   /ext/apps_data/shqipe_home/catalog/groups.txt   key|count
 *   /ext/apps_data/shqipe_home/catalog/<key>.txt    name|path|args|description[|flags]
 * and the Favorites list, which Home puts together itself.
 */

#include "home.h"

#include <assets_icons.h>
#include "shqipe_home_icons.h"

#define GROUPS_MAX 512 // groups.txt is about 150 bytes

const Tile tiles[TILE_COUNT] = {
    {"fav", "Favorites", &I_fav_14x14},
    {"remotes", "Remotes", &A_Infrared_14},
    {"subghz", "Sub-GHz", &A_Sub1ghz_14},
    {"nfc", "NFC", &A_NFC_14},
    {"rfid", "RFID & iButton", &A_125khz_14},
    {"usbbt", "USB & Bluetooth", &A_BadUsb_14},
    {"electronics", "Electronics", &A_GPIO_14},
    {"boards", "Boards & Radios", &I_boards_14x14},
    {"tools", "Tools", &I_tools_14x14},
    {"games", "Games & Media", &I_games_14x14},
    {"settings", "Settings", &A_Settings_14},
    {"all", "All Apps", &A_Plugins_14},
};

const char* list_title(const HomeState* s) {
    return s->kind == ListThings ? "My Things" : tiles[s->tile].title;
}

/* ------------------------------------------------------------ group counts */

static void counts_take_line(HomeState* s, char* line) {
    char* bar = strchr(line, '|');
    if(!bar || line[0] == '#') return;
    *bar = '\0';
    for(size_t t = 0; t < TILE_COUNT; t++) {
        if(strcmp(tiles[t].key, line) == 0) {
            s->tile_count[t] = (uint16_t)atoi(bar + 1);
            s->catalog_ok = true;
        }
    }
}

void catalog_load_counts(Home* app) {
    HomeState* s = &app->s;
    memset(s->tile_count, 0, sizeof(s->tile_count));
    s->catalog_ok = false;
    File* file = storage_file_alloc(app->storage);
    if(storage_file_open(file, GROUPS_FILE, FSAM_READ, FSOM_OPEN_EXISTING)) {
        char* buf = malloc(GROUPS_MAX);
        size_t got = storage_file_read(file, buf, GROUPS_MAX - 1);
        buf[got] = '\0';
        char* line = buf;
        while(line && *line) {
            char* next = strchr(line, '\n');
            if(next) *next++ = '\0';
            counts_take_line(s, line);
            line = next;
        }
        free(buf);
    }
    storage_file_close(file);
    storage_file_free(file);
}

/* ------------------------------------------------------------ Favorites list */

static bool view_write_rows(File* file, const Row* rows, size_t n) {
    bool ok = true;
    for(size_t i = 0; ok && i < n; i++) ok = row_write(file, &rows[i]);
    return ok;
}

static bool view_write_item(File* file, const char* name, const char* path, const char* desc) {
    Row* row = malloc(sizeof(Row));
    row_set(row, name, path, desc);
    bool ok = row_write(file, row);
    free(row);
    return ok;
}

// My Things, the favorites, "Pin a file", then the recent apps
static bool favorites_build_view(Home* app) {
    Row* rows = malloc(sizeof(Row) * (FAV_MAX + RECENT_MAX));
    size_t nf = rows_load(app->storage, FAV_FILE, rows, FAV_MAX);
    if(nf == SIZE_MAX) {
        free(rows);
        return false;
    }
    size_t nr = rows_load(app->storage, RECENT_FILE, rows + nf, RECENT_MAX);
    if(nr == SIZE_MAX) nr = 0;
    app->s.fav_count = nf;
    bool ok = storage_simply_mkdir(app->storage, HOME_DIR);
    File* file = storage_file_alloc(app->storage);
    ok = ok && storage_file_open(file, VIEW_FILE, FSAM_WRITE, FSOM_CREATE_ALWAYS);
    ok = ok && view_write_item(
                   file,
                   "My Things",
                   PATH_THINGS,
                   "Your own saved remotes, signals, cards and keys");
    ok = ok && view_write_rows(file, rows, nf);
    ok = ok && view_write_item(
                   file,
                   "+ Pin a file",
                   PATH_PIN,
                   "Pick a remote, signal, card or script to open in one press");
    if(nr) {
        ok = ok && view_write_item(file, "Recent", PATH_SEP, "");
        ok = ok && view_write_rows(file, rows + nf, nr);
    }
    ok = storage_file_close(file) && ok;
    storage_file_free(file);
    free(rows);
    return ok;
}

/* ------------------------------------------------------------ opening a tile */

void catalog_open_tile(Home* app, uint8_t tile, size_t sel) {
    HomeState* s = &app->s;
    char path[PATH_LEN];
    s->tile = tile;
    if(tile == TILE_FAV) {
        s->kind = ListFavorites;
        if(!favorites_build_view(app)) {
            list_reset(app);
            s->screen = ScreenList;
            s->phase = ListError;
            return;
        }
        strlcpy(path, VIEW_FILE, sizeof(path));
    } else {
        s->kind = tile == TILE_ALL ? ListAllApps : ListCatalog;
        snprintf(path, sizeof(path), "%s/%s.txt", CATALOG_DIR, tiles[tile].key);
    }
    list_open(app, path, sel);
}
