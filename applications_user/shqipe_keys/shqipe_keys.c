/*
 * Quick Keys: entry point, input, assigning a file to a slot, opening a slot.
 *
 * Buttons on a ring:
 *   Up / Down / Left / Right / OK, short   open that slot (empty slot: assign)
 *   the same button, held                   assign: pick a file; a filled slot
 *                                           first asks Replace / Clear / Cancel
 *   Back, short                             exit
 *   Back, held                              next ring (wraps to the first)
 *
 * Opening a slot hands over to the firmware's own app through the loader's
 * launch queue, the way SHQIPE Home does: first the target app with the file's
 * path as its argument, then Quick Keys itself with "r=<ring>" (1-based), then
 * this instance exits. When the target app closes, the loader starts Quick Keys
 * again on the same ring.
 *
 * Threads: the app thread does all storage, dialog and loader work with the
 * mutex released, and takes it only to change the model. The GUI thread takes
 * it only to draw, so it never waits on the SD card.
 */

#include "shqipe_keys.h"

#include <dialogs/dialogs.h>
#include <loader/loader.h>

// Where fbt installs this app (fap_category "Main"); used if the loader cannot tell
#define KEYS_APP_PATH EXT_PATH("apps/Main/shqipe_keys.fap")
#define NOTICE_MS     1500

static const char sd_hint[] = "Check the SD card";

/* ------------------------------------------------------------ model changes */

static void keys_lock(KeysApp* app) {
    furi_check(furi_mutex_acquire(app->mutex, FuriWaitForever) == FuriStatusOk);
}

static void keys_unlock(KeysApp* app) {
    furi_check(furi_mutex_release(app->mutex) == FuriStatusOk);
}

static void keys_show_ring(KeysApp* app) {
    keys_lock(app);
    app->model.screen = KeysScreenRing;
    app->model.pressed = -1;
    keys_unlock(app);
}

// A message that closes by itself after NOTICE_MS, or at the next press
static void keys_notice(KeysApp* app, const char* title, const char* detail) {
    keys_lock(app);
    app->model.notice_title = title;
    app->model.notice_detail = detail;
    app->model.screen = KeysScreenNotice;
    app->model.pressed = -1;
    keys_unlock(app);
    app->notice_until = furi_get_tick() + furi_ms_to_ticks(NOTICE_MS);
}

static void keys_menu_open(KeysApp* app, KeysMenu menu, size_t slot) {
    keys_lock(app);
    app->model.menu = menu;
    app->model.menu_slot = (uint8_t)slot;
    app->model.menu_sel = 0;
    app->model.screen = KeysScreenMenu;
    app->model.pressed = -1;
    keys_unlock(app);
}

static void keys_set_pressed(KeysApp* app, int8_t slot) {
    keys_lock(app);
    app->model.pressed = slot;
    keys_unlock(app);
}

/* ------------------------------------------------------------ actions */

// Bind a path to a slot of the current ring (NULL clears it) and save.
// If saving fails the slot goes back to what it was.
static void keys_rebind(KeysApp* app, size_t slot, const char* path) {
    if(!app->can_save) {
        keys_notice(app, "Could not read keys", sd_hint);
        return;
    }
    char** cell = &app->model.rings[app->model.ring].path[slot];
    char* fresh = path ? strdup(path) : NULL;
    keys_lock(app);
    char* old = *cell;
    *cell = fresh;
    keys_unlock(app);

    if(keys_store_save(app->storage, app->model.rings)) {
        free(old);
    } else {
        keys_lock(app);
        *cell = old;
        keys_unlock(app);
        free(fresh);
        keys_notice(app, "Could not save", sd_hint);
    }
}

// The firmware's file browser, from /ext, any file; only the five kinds are accepted
static void keys_assign(KeysApp* app, size_t slot) {
    keys_set_pressed(app, -1);
    DialogsApp* dialogs = furi_record_open(RECORD_DIALOGS);
    FuriString* path = furi_string_alloc_set_str(STORAGE_EXT_PATH_PREFIX);
    DialogsFileBrowserOptions options;
    dialog_file_browser_set_basic_options(&options, "*", NULL);
    options.base_path = STORAGE_EXT_PATH_PREFIX;
    options.hide_dot_files = true;

    view_port_enabled_set(app->view_port, false);
    bool picked = dialog_file_browser_show(dialogs, path, path, &options);
    view_port_enabled_set(app->view_port, true);
    furi_record_close(RECORD_DIALOGS);

    if(picked) {
        const char* picked_path = furi_string_get_cstr(path);
        if(furi_string_size(path) >= KEYS_PATH_LEN) {
            keys_notice(app, "Path is too long", "255 characters at most");
        } else if(!keys_path_valid(picked_path)) {
            keys_notice(app, "Not a supported file", "Pick .ir .sub .nfc .rfid .ibtn");
        } else {
            keys_rebind(app, slot, picked_path);
        }
    }
    furi_string_free(path);
}

// Hand over to the firmware app for this file, and queue our own return
static void keys_launch(KeysApp* app, KeysKind kind, const char* path) {
    Loader* loader = furi_record_open(RECORD_LOADER);

    FuriString* self = furi_string_alloc();
    if(!loader_get_application_launch_path(loader, self) ||
       furi_string_get_cstr(self)[0] != '/') {
        furi_string_set_str(self, KEYS_APP_PATH);
    }
    char back[8];
    snprintf(back, sizeof(back), "r=%u", (unsigned)(app->model.ring + 1));

    loader_enqueue_launch(loader, keys_kinds[kind].app_path, path, LoaderDeferredLaunchFlagGui);
    loader_enqueue_launch(loader, furi_string_get_cstr(self), back, LoaderDeferredLaunchFlagGui);

    furi_string_free(self);
    furi_record_close(RECORD_LOADER);
    app->running = false;
}

static void keys_open(KeysApp* app, size_t slot) {
    const char* path = app->model.rings[app->model.ring].path[slot];
    if(!path) {
        keys_assign(app, slot);
        return;
    }
    KeysKind kind = keys_kind_of(path);
    if(kind == KeysKindCount) { // cannot happen: only valid bindings are stored
        keys_notice(app, "Not a supported file", "Pick .ir .sub .nfc .rfid .ibtn");
    } else if(storage_sd_status(app->storage) != FSE_OK) {
        // without the card every file looks gone: do not offer to clear the slot
        keys_notice(app, "SD card not ready", sd_hint);
    } else if(!storage_file_exists(app->storage, path)) {
        keys_menu_open(app, KeysMenuGone, slot);
    } else if(!storage_file_exists(app->storage, keys_kinds[kind].app_path)) {
        keys_notice(app, "App not installed", keys_kinds[kind].app_name);
    } else {
        keys_launch(app, kind, path);
    }
}

static void keys_menu_choose(KeysApp* app) {
    KeysMenu menu = app->model.menu;
    size_t slot = app->model.menu_slot;
    uint8_t choice = app->model.menu_sel;
    keys_show_ring(app);
    if(menu == KeysMenuAssign) {
        if(choice == KeysAssignReplace) {
            keys_assign(app, slot);
        } else if(choice == KeysAssignClear) {
            keys_rebind(app, slot, NULL);
        }
    } else if(menu == KeysMenuGone && choice == KeysGoneClear) {
        keys_rebind(app, slot, NULL);
    }
}

/* ------------------------------------------------------------ input */

static int8_t keys_slot_of(InputKey key) {
    switch(key) {
    case InputKeyUp:
        return KeysSlotUp;
    case InputKeyDown:
        return KeysSlotDown;
    case InputKeyLeft:
        return KeysSlotLeft;
    case InputKeyRight:
        return KeysSlotRight;
    case InputKeyOk:
        return KeysSlotOk;
    default:
        return -1;
    }
}

static void keys_ring_input(KeysApp* app, const InputEvent* event) {
    if(event->key == InputKeyBack) {
        if(event->type == InputTypeShort) {
            app->running = false;
        } else if(event->type == InputTypeLong) {
            keys_lock(app);
            app->model.ring = (app->model.ring + 1) % KEYS_RINGS;
            app->model.pressed = -1;
            keys_unlock(app);
        }
        return;
    }
    int8_t slot = keys_slot_of(event->key);
    if(slot < 0) return;
    switch(event->type) {
    case InputTypePress:
        keys_set_pressed(app, slot);
        break;
    case InputTypeRelease:
        keys_set_pressed(app, -1);
        break;
    case InputTypeShort:
        keys_open(app, slot);
        break;
    case InputTypeLong:
        if(app->model.rings[app->model.ring].path[slot]) {
            keys_menu_open(app, KeysMenuAssign, slot);
        } else {
            keys_assign(app, slot);
        }
        break;
    default:
        break;
    }
}

// Short presses only: the button that was held to open the menu keeps sending
// repeats until it is let go, and those must not move the selection.
static void keys_menu_input(KeysApp* app, const InputEvent* event) {
    if(event->type != InputTypeShort) return;
    uint8_t count = keys_menus[app->model.menu].count;
    switch(event->key) {
    case InputKeyUp:
        keys_lock(app);
        app->model.menu_sel = (app->model.menu_sel + count - 1) % count;
        keys_unlock(app);
        break;
    case InputKeyDown:
        keys_lock(app);
        app->model.menu_sel = (app->model.menu_sel + 1) % count;
        keys_unlock(app);
        break;
    case InputKeyOk:
        keys_menu_choose(app);
        break;
    case InputKeyBack:
        keys_show_ring(app);
        break;
    default:
        break;
    }
}

static void keys_input(KeysApp* app, const InputEvent* event) {
    switch(app->model.screen) {
    case KeysScreenRing:
        keys_ring_input(app, event);
        break;
    case KeysScreenMenu:
        keys_menu_input(app, event);
        break;
    case KeysScreenNotice:
        if(event->type == InputTypeShort) keys_show_ring(app);
        break;
    }
}

// Called on the GUI thread: never waits. A full queue drops the event.
static void keys_input_callback(InputEvent* event, void* context) {
    KeysApp* app = context;
    furi_message_queue_put(app->input_queue, event, 0);
}

/* ------------------------------------------------------------ entry */

// "r=<ring>", 1-based: the argument this app queues for its own return
static uint8_t keys_start_ring(const char* args) {
    if(args && strncmp(args, "r=", 2) == 0) {
        unsigned long ring = strtoul(args + 2, NULL, 10);
        if(ring >= 1 && ring <= KEYS_RINGS) return (uint8_t)(ring - 1);
    }
    return 0;
}

int32_t shqipe_keys_app(void* p) {
    KeysApp* app = malloc(sizeof(KeysApp));
    memset(app, 0, sizeof(KeysApp));
    app->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    app->input_queue = furi_message_queue_alloc(8, sizeof(InputEvent));
    app->storage = furi_record_open(RECORD_STORAGE);
    app->model.ring = keys_start_ring(p);
    app->model.pressed = -1;
    app->running = true;

    // Nothing draws yet, so the model needs no lock here
    KeysLoad load = keys_store_load(app->storage, app->model.rings);
    app->can_save = load != KeysLoadError;
    if(!app->can_save) keys_notice(app, "Could not read keys", sd_hint);

    app->view_port = view_port_alloc();
    view_port_draw_callback_set(app->view_port, keys_draw_callback, app);
    view_port_input_callback_set(app->view_port, keys_input_callback, app);
    app->gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(app->gui, app->view_port, GuiLayerFullscreen);

    InputEvent event;
    while(app->running) {
        uint32_t wait = FuriWaitForever;
        if(app->model.screen == KeysScreenNotice) {
            int32_t left = (int32_t)(app->notice_until - furi_get_tick());
            wait = left > 0 ? (uint32_t)left : 0;
        }
        if(furi_message_queue_get(app->input_queue, &event, wait) == FuriStatusOk) {
            keys_input(app, &event);
        } else if(app->model.screen == KeysScreenNotice) {
            keys_show_ring(app);
        }
        view_port_update(app->view_port);
    }

    gui_remove_view_port(app->gui, app->view_port);
    view_port_free(app->view_port);
    furi_record_close(RECORD_GUI);
    keys_store_free(app->model.rings);
    furi_record_close(RECORD_STORAGE);
    furi_message_queue_free(app->input_queue);
    furi_mutex_free(app->mutex);
    free(app);
    return 0;
}
