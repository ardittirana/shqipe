// Run the real Home selection and launch code against mock peripherals.
#include <assert.h>
#include <stdlib.h>
#include "home.h"
#include <loader/loader.h>
#include "test_tiles.h"

static struct { char path[128], args[128]; } calls[2];
static unsigned count, consumed;
static const char* missing;
static bool mounted = true;
static unsigned recent_count, animations;

const ThingKind thing_kinds[THING_KINDS] = {
    {"Infrared", "", ".ir", "IR"}, {"NFC", "", ".nfc", "NFC"},
    {"RFID", "", ".rfid", "RFID"}, {"iButton", "", ".ibtn", "ibtn"},
    {"Sub-GHz", "", ".sub", "sub"},
};

IconAnimation* icon_animation_alloc(const Icon* icon) {
    assert(icon->frames > 1 && icon->rate);
    IconAnimation* anim = malloc(sizeof(*anim));
    *anim = *icon;
    return anim;
}
void icon_animation_start(IconAnimation* a) { assert(a->rate); animations++; }
void icon_animation_stop(IconAnimation* a) { assert(a->rate); animations--; }
void icon_animation_free(IconAnimation* a) { free(a); }
int storage_sd_status(Storage* storage) { (void)storage; return mounted ? FSE_OK : 1; }
bool storage_file_exists(Storage* storage, const char* path) {
    (void)storage;
    return !missing || strcmp(missing, path);
}
bool recent_add(Storage* storage, const Row* row) {
    (void)storage;
    assert(row->path[0] == '/');
    recent_count++;
    return true;
}
void home_toast(Home* app, const char* text) {
    snprintf(app->s.toast, sizeof app->s.toast, "%s", text);
}
void loader_enqueue_launch(Loader* loader, const char* path, const char* args,
                           LoaderDeferredLaunchFlag flags) {
    (void)loader;
    assert(flags == LoaderDeferredLaunchFlagGui && count < 2);
    snprintf(calls[count].path, sizeof calls[count].path, "%s", path);
    snprintf(calls[count++].args, sizeof calls[0].args, "%s", args ? args : "");
}
static void expect(const char* name, const char* args) {
    assert(consumed < count);
    assert(!strcmp(calls[consumed].path, name));
    assert(!strcmp(calls[consumed].args, args ? args : ""));
    if(++consumed == 2) consumed = count = 0;
}
static void blocked(Home* home, Row* row, const char* error) {
    unsigned count = recent_count;
    launch_row(home, row);
    assert(home->running && !count && count == recent_count);
    assert(!strcmp(home->s.toast, error));
}
int main(void) {
    Home home = {.running = true};
    unsigned stills = 0;
    for(unsigned i = 0; i < TILE_COUNT; i++) {
        grid_select(&home, i);
        assert(home.s.tile == i && animations == (tiles[i].icon->frames > 1));
        if(!animations) stills++;
    }
    grid_select(&home, TILE_FAV);
    assert(!animations && stills == 4);
    Row row = {.path = "/ext/apps/Tools/appsearch.fap"};
    mounted = false;
    blocked(&home, &row, "SD card not ready");
    mounted = true;
    missing = row.path;
    blocked(&home, &row, "App missing on SD card");
    Row js = {.path = "/ext/apps/Main/js_app.fap", .args = "/ext/apps/Scripts/demo.js"};
    missing = js.args;
    blocked(&home, &js, "Saved file missing");
    missing = "/ext/apps_data/js_app/plugins/mjs_engine.fal";
    blocked(&home, &js, "JS engine missing");
    missing = NULL;
    Row self = {.path = HOME_PATH};
    blocked(&home, &self, "Home already open");
    home.s.kind = ListCatalog;
    home.s.tile = 8;
    home.s.sel = 10;
    launch_row(&home, &row);
    assert(!home.running && recent_count == 1);
    expect(row.path, NULL);
    expect(HOME_PATH, "t=8;s=10;v=0");
    assert(!count);

    // Script launch and a return to the same saved file.
    home.s.kind = ListThings;
    home.s.tile = 0;
    launch_row(&home, &js);
    expect(js.path, js.args);
    expect(HOME_PATH, "t=0;s=10;v=1");
    uint8_t tile;
    size_t sel;
    bool things;
    assert(parse_return_args("t=0;s=10;v=1", &tile, &sel, &things));
    assert(tile == 0 && sel == 10 && things);
    assert(!parse_return_args("t=12;s=1", &tile, &sel, &things));
    assert(!strcmp(app_for_file("TV.IR"), "IR"));
    assert(!app_for_file("TV.nope"));
    home.s.kind = ListFavorites;
    home.s.fav_count = 3;
    launch_row(&home, &row);
    expect(row.path, NULL);
    expect(HOME_PATH, "t=0;s=6;v=0");

    assert(!count);
    puts("PASS: 12 tiles, missing resources, launch order and return state");
}
