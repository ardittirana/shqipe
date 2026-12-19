// Country setup for a device missing its local Sub-GHz profile.
#include <furi.h>
#include <furi_hal_region.h>
#include <storage/storage.h>
#include <dialogs/dialogs.h>
#include <gui/gui.h>
#include <gui/modules/submenu.h>
#include <gui/view_dispatcher.h>
#include <power/power_service/power.h>

typedef struct {
    const char* name;
    const char* code;
    uint8_t size;
    const char* data;
} Country;
#include "profiles.h"

#define REGION INT_PATH(".region_data")
#define DRAFT  INT_PATH(".shqipe_region.tmp")
#define GROUP  1000U

typedef struct {
    ViewDispatcher* dispatcher;
    Submenu* menu;
    DialogsApp* dialogs;
    Storage* storage;
    bool listing;
    uint32_t group;
    bool reboot;
} Setup;

static DialogMessageButton prompt(
    Setup* app, const char* title, const char* body, const char* action) {
    DialogMessage* box = dialog_message_alloc();
    dialog_message_set_header(box, title, 64, 2, AlignCenter, AlignTop);
    dialog_message_set_text(box, body, 64, 20, AlignCenter, AlignTop);
    dialog_message_set_buttons(box, action ? "Back" : NULL, action ? NULL : "OK", action);
    DialogMessageButton result = dialog_message_show(app->dialogs, box);
    dialog_message_free(box);
    return result;
}

static bool save_missing(Storage* storage, const Country* item) {
    if(storage_sd_status(storage) != FSE_OK || furi_hal_region_is_provisioned() ||
       storage_common_stat(storage, REGION, NULL) != FSE_NOT_EXIST) return false;
    File* file = storage_file_alloc(storage);
    bool created = storage_file_open(file, DRAFT, FSAM_WRITE, FSOM_CREATE_NEW);
    bool ok = created && storage_file_write(file, item->data, item->size) == item->size &&
              storage_file_sync(file);
    ok = storage_file_close(file) && ok;
    if(ok) {
        uint8_t bytes[128];
        ok = storage_file_open(file, DRAFT, FSAM_READ, FSOM_OPEN_EXISTING) &&
             storage_file_read(file, bytes, item->size) == item->size &&
             memcmp(item->data, bytes, item->size) == 0;
        ok = storage_file_close(file) && ok;
    }
    storage_file_free(file);
    if(ok) ok = storage_common_rename_safe(storage, DRAFT, REGION) == FSE_OK;
    if(created && !ok) storage_common_remove(storage, DRAFT);
    return ok;
}

static void select_item(void* context, uint32_t index) {
    Setup* app = context;
    view_dispatcher_send_custom_event(app->dispatcher, index);
}

static void groups(Setup* app) {
    app->listing = false;
    submenu_reset(app->menu);
    submenu_set_header(app->menu, "Country first letter");
    for(size_t i = 0; i < COUNT_OF(countries); i++) {
        char initial = countries[i].name[0];
        if(i && countries[i - 1].name[0] == initial) continue;
        char label[32];
        size_t end = i + 1;
        while(end < COUNT_OF(countries) && countries[end].name[0] == initial) end++;
        snprintf(label, sizeof(label), "%c   (%u)", initial, (unsigned)(end - i));
        submenu_add_item(app->menu, label, GROUP + i, select_item, app);
    }
    submenu_set_selected_item(app->menu, app->group);
}

static bool back(void* context) {
    Setup* app = context;
    if(!app->listing) return false;
    groups(app);
    return true;
}

static bool handle(void* context, uint32_t index) {
    Setup* app = context;
    if(index >= GROUP && index - GROUP < COUNT_OF(countries)) {
        app->group = index;
        app->listing = true;
        submenu_reset(app->menu);
        submenu_set_header(app->menu, "Where are you now?");
        size_t first = index - GROUP;
        for(size_t i = first; i < COUNT_OF(countries); i++) {
            if(countries[i].name[0] != countries[first].name[0]) break;
            submenu_add_item(app->menu, countries[i].name, i, select_item, app);
        }
        return true;
    }
    if(index >= COUNT_OF(countries)) return false;
    const Country* country = &countries[index];
    if(prompt(app, country->name, "Use this location?\nSave and restart.", "Apply") !=
       DialogMessageButtonRight) return true;
    app->reboot = save_missing(app->storage, country);
    if(!app->reboot) {
        prompt(app, "Setup stopped", "Check card or use\nqFlipper for setup.", NULL);
    }
    view_dispatcher_stop(app->dispatcher);
    return true;
}

int32_t shqipe_country_app(void* args) {
    UNUSED(args);
    Setup app = {.group = GROUP};
    app.dialogs = furi_record_open(RECORD_DIALOGS);
    app.storage = furi_record_open(RECORD_STORAGE);
    const char* region = furi_hal_region_get_name();
    if(furi_hal_region_is_provisioned()) {
        const char* name = region;
        for(size_t i = 0; i < COUNT_OF(countries); i++) {
            if(strcmp(region, countries[i].code) == 0) name = countries[i].name;
        }
        prompt(&app, name, "Region already set.\nUse qFlipper to update.", NULL);
    } else if(storage_sd_status(app.storage) != FSE_OK) {
        prompt(&app, "Card unavailable", "Insert the microSD\nand reopen Country.", NULL);
    } else {
        Gui* gui = furi_record_open(RECORD_GUI);
        app.dispatcher = view_dispatcher_alloc();
        app.menu = submenu_alloc();
        view_dispatcher_set_event_callback_context(app.dispatcher, &app);
        view_dispatcher_set_navigation_event_callback(app.dispatcher, back);
        view_dispatcher_set_custom_event_callback(app.dispatcher, handle);
        view_dispatcher_add_view(app.dispatcher, 0, submenu_get_view(app.menu));
        groups(&app);
        view_dispatcher_attach_to_gui(app.dispatcher, gui, ViewDispatcherTypeFullscreen);
        view_dispatcher_switch_to_view(app.dispatcher, 0);
        view_dispatcher_run(app.dispatcher);
        view_dispatcher_remove_view(app.dispatcher, 0);
        submenu_free(app.menu);
        view_dispatcher_free(app.dispatcher);
        furi_record_close(RECORD_GUI);
    }
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_DIALOGS);
    if(app.reboot) {
        Power* power = furi_record_open(RECORD_POWER);
        power_reboot(power, PowerBootModeNormal);
        furi_record_close(RECORD_POWER);
    }
    return 0;
}
