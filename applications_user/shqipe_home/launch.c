// Home selection and handoff. No storage or loader calls while holding the GUI mutex.
#include "home.h"
#include <loader/loader.h>

// Select a tile and animate its icon
void grid_select(Home* app, uint8_t tile) {
    const Icon* icon = tiles[tile].icon;
    IconAnimation* anim = NULL;
    if(icon_get_frame_count(icon) > 1) {
        anim = icon_animation_alloc(icon);
        icon_animation_start(anim);
    }
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    IconAnimation* old = app->anim;
    app->anim = anim;
    app->anim_tile = tile;
    furi_mutex_release(app->mutex);
    if(old) {
        icon_animation_stop(old);
        icon_animation_free(old);
    }
    app->s.tile = tile;
}

// Start the app of a row and queue Home behind it, to come back to this list and row
void launch_row(Home* app, const Row* row) {
    const HomeState* s = &app->s;
    // Stay in this list on a stale catalog, moved favorite or removed card.
    if(storage_sd_status(app->storage) != FSE_OK) {
        home_toast(app, "SD card not ready");
        return;
    }
    if(!strcasecmp(row->path, HOME_PATH)) {
        home_toast(app, "Home already open");
        return;
    }
    if(!storage_file_exists(app->storage, row->path)) {
        home_toast(app, "App missing on SD card");
        return;
    }
    if(row->args[0] == '/' && !storage_file_exists(app->storage, row->args)) {
        home_toast(app, "Saved file missing");
        return;
    }
    if(row->args[0] && !strcasecmp(row->path, EXT_PATH("apps/Main/js_app.fap")) &&
       !storage_file_exists(app->storage, EXT_PATH("apps_data/js_app/plugins/mjs_engine.fal"))) {
        home_toast(app, "JS engine missing");
        return;
    }
    char back[40];
    unsigned things = s->kind == ListThings ? 1 : 0;
    // The selected recent entry moves to the front after a successful save.
    size_t sel = s->sel;
    if(!recent_add(app->storage, row)) {
        FURI_LOG_W(TAG, "Recent apps not saved");
    } else if(s->kind == ListFavorites && sel >= s->fav_count + 3) {
        sel = s->fav_count + 3;
    }
    snprintf(back, sizeof(back), "t=%u;s=%u;v=%u", s->tile, (unsigned)sel, things);
    Loader* loader = furi_record_open(RECORD_LOADER);
    loader_enqueue_launch(
        loader, row->path, row->args[0] ? row->args : NULL, LoaderDeferredLaunchFlagGui);
    loader_enqueue_launch(loader, HOME_PATH, back, LoaderDeferredLaunchFlagGui);
    furi_record_close(RECORD_LOADER);
    app->running = false;
}

// The app that opens a saved file, by its extension; NULL when none does
const char* app_for_file(const char* path) {
    const char* dot = strrchr(path, '.');
    if(!dot) return NULL;
    for(size_t i = 0; i < THING_KINDS; i++) {
        if(strcasecmp(dot, thing_kinds[i].ext) == 0) return thing_kinds[i].app;
    }
    if(strcasecmp(dot, ".js") == 0) return EXT_PATH("apps/Main/js_app.fap");
    bool script = strcasecmp(dot, ".txt") == 0 && strstr(path, "/badusb/");
    return script ? EXT_PATH("apps/Tools/bad_kb.fap") : NULL;
}

// "t=<tile>;s=<row>" from the launch queue, with ";v=1" when the list was My Things
bool parse_return_args(const char* args, uint8_t* tile, size_t* sel, bool* things) {
    unsigned t = 0, s = 0, v = 0;
    if(!args || !args[0]) return false;
    if(sscanf(args, "t=%u;s=%u;v=%u", &t, &s, &v) < 2 || t >= TILE_COUNT) return false;
    *tile = (uint8_t)t;
    *sel = s;
    *things = v == 1;
    return true;
}
