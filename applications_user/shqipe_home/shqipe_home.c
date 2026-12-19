/*
 * SHQIPE Home: the dashboard that opens at power-on.
 *
 * Grid of 12 groups -> list of apps in that group -> launch.
 * After a launched app closes, the loader's launch queue brings Home back
 * to the same list and row. Favorites and recent apps live on the SD card.
 *
 * This file: entry point, event loop, buttons and what they start.
 * The other modules are listed in home.h.
 *
 * Buttons
 *   Grid       arrows move, OK opens the group, hold OK = Find (All Apps with the A-Z
 *              rail), Back leaves Home for the desktop
 *   Lists      Up/Down one row (holding goes faster), Left/Right one screen,
 *              OK opens, hold OK pins or unpins a favorite, Back returns
 *   All Apps   Left/Right jump to the previous/next initial letter
 *   My Things  hold Right scans the folders again, Back returns to Favorites
 */

#include "home.h"

#include <dialogs/dialogs.h>
#include <toolbox/path.h>

/* ------------------------------------------------------------ timers */

// A deadline in kernel ticks; 0 means "not set"
static uint32_t timer_set(uint32_t ms) {
    uint32_t deadline = furi_get_tick() + furi_ms_to_ticks(ms);
    return deadline ? deadline : 1;
}

static bool timer_on(uint32_t deadline, uint32_t now) {
    return deadline != 0 && (int32_t)(deadline - now) > 0;
}

// The shorter of wait and the time left to a running deadline
static uint32_t timer_cap(uint32_t wait, uint32_t deadline, uint32_t now) {
    if(!timer_on(deadline, now)) return wait;
    uint32_t left = deadline - now;
    return left < wait ? left : wait;
}

void home_toast(Home* app, const char* text) {
    strlcpy(app->s.toast, text, sizeof(app->s.toast));
    app->toast_until = timer_set(TOAST_MS);
}

static void hint_show(Home* app) {
    app->hint_until = timer_set(HINT_MS);
}

// A hold did its job: the repeats that follow while the key stays down are dropped
static void hold_done(Home* app, InputKey key) {
    app->held_key = key;
    app->held = true;
}

/* ------------------------------------------------------------ screen */

// The footer hint of a list: shown for a moment after opening it, and for rows
// that have no description. Only rows that start an app can be pinned.
static const char* list_hint(const Home* app, uint32_t now) {
    const HomeState* s = &app->s;
    if(s->screen != ScreenList) return NULL;
    if(s->phase == ListScanning) return "Back: cancel";
    if(s->phase != ListReady || s->count == 0 || s->current.path[0] != '/') return NULL;
    if(s->current.desc[0] && !timer_on(app->hint_until, now)) return NULL;
    if(s->kind == ListAllApps) return "Left/Right: A-Z  Hold OK: pin";
    if(s->kind == ListThings) return "Hold OK: pin, hold Right: scan";
    bool pinned = s->kind == ListFavorites && s->sel >= 1 && s->sel <= s->fav_count;
    return pinned ? "Hold OK: unpin" : "Hold OK: pin to Favorites";
}

// Hand the current state to the draw callback and ask for a redraw
void home_publish(Home* app) {
    HomeState* s = &app->s;
    uint32_t now = furi_get_tick();
    s->toast_on = timer_on(app->toast_until, now);
    if(!timer_on(app->overlay_until, now)) s->overlay = '\0';
    s->hint = list_hint(app, now);
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    app->view = app->s;
    furi_mutex_release(app->mutex);
    view_port_update(app->view_port);
}

/* ------------------------------------------------------------ actions */

static const char* fav_message(FavResult result) {
    switch(result) {
    case FavAdded:
        return "Pinned";
    case FavRemoved:
        return "Unpinned";
    case FavFull:
        return "Favorites full";
    case FavExists:
        return "Already pinned";
    default:
        return "Not saved: card error";
    }
}

// Pin the file picked in the browser. Returns the toast text.
static const char* pin_picked(Home* app, FuriString* path) {
    const char* p = furi_string_get_cstr(path);
    const char* dot = strrchr(p, '.');
    bool is_app = dot && strcasecmp(dot, ".fap") == 0;
    const char* opener = is_app ? p : app_for_file(p);
    if(!opener) return "No app opens this file";
    if(!strcasecmp(opener, HOME_PATH)) return "Home already open";
    if(strlen(p) >= ARGS_LEN) return "Path too long to pin";
    Row* row = malloc(sizeof(Row));
    FuriString* name = furi_string_alloc();
    path_extract_filename(path, name, true);
    row_set(row, furi_string_get_cstr(name), opener, p);
    if(!is_app) strlcpy(row->args, p, ARGS_LEN);
    furi_string_free(name);
    const char* message = fav_message(favorite_add(app->storage, row));
    free(row);
    return message;
}

// "+ Pin a file": the firmware's file browser, then back to Favorites
static void pin_file(Home* app) {
    size_t sel = app->s.sel;
    DialogsApp* dialogs = furi_record_open(RECORD_DIALOGS);
    FuriString* path = furi_string_alloc_set(EXT_PATH(""));
    DialogsFileBrowserOptions opts;
    dialog_file_browser_set_basic_options(&opts, "*", NULL);
    opts.base_path = EXT_PATH("");
    opts.hide_dot_files = true;

    view_port_enabled_set(app->view_port, false);
    bool picked = dialog_file_browser_show(dialogs, path, path, &opts);
    view_port_enabled_set(app->view_port, true);
    furi_record_close(RECORD_DIALOGS);

    const char* message = picked ? pin_picked(app, path) : NULL;
    furi_string_free(path);
    catalog_open_tile(app, TILE_FAV, sel);
    if(message) home_toast(app, message);
}

// Settings row "Home at power-on": the desktop looks for the autostart_off file
static void toggle_autostart(Home* app) {
    HomeState* s = &app->s;
    if(s->autostart_on) {
        File* file = storage_file_alloc(app->storage);
        if(!storage_simply_mkdir(app->storage, HOME_DIR) ||
           !storage_file_open(file, AUTOSTART_OFF, FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
            FURI_LOG_E(TAG, "Cannot write %s", AUTOSTART_OFF);
        }
        storage_file_close(file);
        storage_file_free(file);
    } else if(!storage_simply_remove(app->storage, AUTOSTART_OFF)) {
        FURI_LOG_E(TAG, "Cannot remove %s", AUTOSTART_OFF);
    }
    // say what the card says now, also when the change did not go through
    s->autostart_on = !storage_file_exists(app->storage, AUTOSTART_OFF);
    home_toast(app, s->autostart_on ? "Home at power-on: On" : "Home at power-on: Off");
}

// OK on the selected row
static void activate_current(Home* app) {
    HomeState* s = &app->s;
    const Row* row = &s->current;
    if(s->count == 0) return;
    if(strcmp(row->path, PATH_AUTOSTART) == 0) {
        toggle_autostart(app);
    } else if(strcmp(row->path, PATH_PIN) == 0) {
        pin_file(app);
    } else if(strcmp(row->path, PATH_THINGS) == 0) {
        things_open(app, 0);
        hint_show(app);
    } else if(row->path[0] == '/') {
        launch_row(app, row);
    } else {
        home_toast(app, "Cannot read app entry");
    }
}

// Hold OK on a row that starts an app: pin it, or unpin it when it is pinned
static void toggle_favorite_current(Home* app) {
    HomeState* s = &app->s;
    if(s->count == 0 || s->current.path[0] != '/') return;
    home_toast(app, fav_message(favorite_toggle(app->storage, &s->current)));
    if(s->kind == ListFavorites) catalog_open_tile(app, TILE_FAV, s->sel);
}

// Back in a list: My Things returns to Favorites, every other list to the grid
static void list_back(Home* app) {
    HomeState* s = &app->s;
    if(s->kind == ListThings) {
        things_stop(app);
        catalog_open_tile(app, TILE_FAV, 0);
        return;
    }
    s->screen = ScreenGrid;
    s->overlay = '\0';
    s->idle_ticks = 0;
    catalog_load_counts(app);
}

// Find: All Apps, where Left and Right jump from letter to letter
static void open_find(Home* app) {
    grid_select(app, TILE_ALL);
    catalog_open_tile(app, TILE_ALL, 0);
    hint_show(app);
}

/* ------------------------------------------------------------ input */

static void grid_input(Home* app, const InputEvent* ev) {
    HomeState* s = &app->s;
    uint8_t t = s->tile;
    s->idle_ticks = 0;
    if(ev->key == InputKeyOk && ev->type == InputTypeLong) {
        hold_done(app, ev->key);
        open_find(app);
        return;
    }
    if(ev->type != InputTypeShort && ev->type != InputTypeRepeat) return;
    switch(ev->key) {
    case InputKeyRight:
        grid_select(app, (t + 1) % TILE_COUNT);
        break;
    case InputKeyLeft:
        grid_select(app, (t + TILE_COUNT - 1) % TILE_COUNT);
        break;
    case InputKeyDown:
        grid_select(app, (t + GRID_COLS) % TILE_COUNT);
        break;
    case InputKeyUp:
        grid_select(app, (t + TILE_COUNT - GRID_COLS) % TILE_COUNT);
        break;
    case InputKeyOk:
        if(ev->type == InputTypeShort) {
            catalog_open_tile(app, t, 0);
            hint_show(app);
        }
        break;
    case InputKeyBack:
        if(ev->type == InputTypeShort) app->running = false;
        break;
    default:
        break;
    }
}

// Rows per Up/Down event: one, then more the longer the key is held
static int list_stride(Home* app, const InputEvent* ev) {
    if(ev->type != InputTypeRepeat) {
        app->repeat_run = 0;
        return 1;
    }
    if(app->repeat_run < UINT8_MAX) app->repeat_run++;
    if(app->repeat_run < 6) return 1;
    return app->repeat_run < 16 ? 2 : LIST_ROWS;
}

// Left/Right: the A-Z rail in All Apps, one screen of rows everywhere else
static void list_side(Home* app, int dir) {
    if(app->s.kind != ListAllApps) {
        list_move(app, dir * LIST_ROWS);
    } else if(list_jump_letter(app, dir)) {
        app->overlay_until = timer_set(OVERLAY_MS);
    }
}

static void list_hold(Home* app, const InputEvent* ev) {
    if(ev->key == InputKeyOk) {
        hold_done(app, ev->key);
        toggle_favorite_current(app);
    } else if(ev->key == InputKeyRight && app->s.kind == ListThings) {
        hold_done(app, ev->key);
        things_rescan(app);
    }
}

static void list_input(Home* app, const InputEvent* ev) {
    app->hint_until = 0;
    if(app->s.phase != ListReady) {
        if(ev->key == InputKeyBack && ev->type == InputTypeShort) list_back(app);
        if(app->s.phase == ListError && ev->key == InputKeyRight && ev->type == InputTypeLong) {
            list_hold(app, ev);
        }
        return;
    }
    if(ev->type == InputTypeLong) {
        list_hold(app, ev);
        return;
    }
    if(ev->type != InputTypeShort && ev->type != InputTypeRepeat) return;
    switch(ev->key) {
    case InputKeyUp:
        list_move(app, -list_stride(app, ev));
        break;
    case InputKeyDown:
        list_move(app, list_stride(app, ev));
        break;
    case InputKeyLeft:
        list_side(app, -1);
        break;
    case InputKeyRight:
        list_side(app, 1);
        break;
    case InputKeyOk:
        if(ev->type == InputTypeShort) activate_current(app);
        break;
    case InputKeyBack:
        if(ev->type == InputTypeShort) list_back(app);
        break;
    default:
        break;
    }
}

static void home_input(Home* app, const InputEvent* ev) {
    if(ev->type == InputTypePress || ev->type == InputTypeRelease) {
        if(ev->key == app->held_key) app->held = false;
        app->repeat_run = 0;
        return;
    }
    if(ev->type == InputTypeRepeat && app->held && ev->key == app->held_key) return;
    if(app->s.screen == ScreenGrid) {
        grid_input(app, ev);
    } else {
        list_input(app, ev);
    }
}

static void input_callback(InputEvent* event, void* context) {
    Home* app = context;
    furi_message_queue_put(app->input_queue, event, 0);
}

/* ------------------------------------------------------------ event loop */

// Four times a second: clock, marquee, and the turn of the daily card
static void home_tick(Home* app) {
    HomeState* s = &app->s;
    s->ticks++;
    if(s->screen == ScreenGrid) s->idle_ticks++;
    if(s->ticks % 4 == 0) status_update(app);
    if(s->ticks > 4) s->marquee++;
}

static void home_ticks_due(Home* app) {
    uint32_t now = furi_get_tick();
    if((int32_t)(now - app->next_tick) < 0) return;
    home_tick(app);
    app->next_tick += furi_ms_to_ticks(TICK_MS);
    if((int32_t)(now - app->next_tick) >= 0) app->next_tick = now + furi_ms_to_ticks(TICK_MS);
}

// How long the loop may sleep: to the next tick, or to the end of an overlay, hint or toast
static uint32_t home_wait(const Home* app) {
    uint32_t now = furi_get_tick();
    int32_t to_tick = (int32_t)(app->next_tick - now);
    uint32_t wait = to_tick > 0 ? (uint32_t)to_tick : 0;
    wait = timer_cap(wait, app->overlay_until, now);
    wait = timer_cap(wait, app->hint_until, now);
    return timer_cap(wait, app->toast_until, now);
}

static void home_run(Home* app) {
    InputEvent ev;
    app->next_tick = furi_get_tick() + furi_ms_to_ticks(TICK_MS);
    while(app->running) {
        if(furi_message_queue_get(app->input_queue, &ev, home_wait(app)) == FuriStatusOk) {
            home_input(app, &ev);
        }
        home_ticks_due(app);
        things_poll(app);
        daily_poll(app);
        home_publish(app);
    }
}

/* ------------------------------------------------------------ entry */

static Home* home_alloc(void) {
    Home* app = malloc(sizeof(Home));
    memset(app, 0, sizeof(Home));
    app->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    app->input_queue = furi_message_queue_alloc(8, sizeof(InputEvent));
    app->storage = furi_record_open(RECORD_STORAGE);
    app->view_port = view_port_alloc();
    view_port_draw_callback_set(app->view_port, home_draw, app);
    view_port_input_callback_set(app->view_port, input_callback, app);
    app->running = true;
    return app;
}

// First screen: the grid, or the list and row Home was on before it launched an app
static void home_start(Home* app, const char* args) {
    uint8_t tile = 1;
    size_t sel = 0;
    bool things = false;
    list_reset(app);
    app->s.autostart_on = !storage_file_exists(app->storage, AUTOSTART_OFF);
    status_update(app);
    catalog_load_counts(app);
    bool returning = parse_return_args(args, &tile, &sel, &things);
    grid_select(app, tile);
    if(returning && things) {
        things_open(app, sel);
    } else if(returning) {
        catalog_open_tile(app, tile, sel);
    }
    if(!returning) daily_start(app);
    home_publish(app);
    app->gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(app->gui, app->view_port, GuiLayerFullscreen);
}

// Workers first (they are joined), then the screen, then what they all used
static void home_free(Home* app) {
    things_stop(app);
    daily_stop(app);
    gui_remove_view_port(app->gui, app->view_port);
    view_port_free(app->view_port);
    furi_record_close(RECORD_GUI);
    if(app->anim) {
        icon_animation_stop(app->anim);
        icon_animation_free(app->anim);
    }
    list_free(app);
    furi_record_close(RECORD_STORAGE);
    furi_message_queue_free(app->input_queue);
    furi_mutex_free(app->mutex);
    free(app);
}

int32_t shqipe_home_app(void* p) {
    Home* app = home_alloc();
    home_start(app, p);
    home_run(app);
    home_free(app);
    return 0;
}
