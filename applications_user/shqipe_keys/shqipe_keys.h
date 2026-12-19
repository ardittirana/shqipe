/*
 * SHQIPE Quick Keys: a remote control for the owner's own saved files.
 *
 * Five buttons (Up, Down, Left, Right, OK), each bound to one saved .ir, .sub,
 * .nfc, .rfid or .ibtn file. A press opens that file in the firmware's own app;
 * Back from that app returns here, on the same ring. Four rings of five slots.
 * Quick Keys never transmits or emulates anything itself.
 *
 * shqipe_keys.c  entry point, input, assigning a file, opening a slot
 * keys_store.c   keys.txt: the file format, load and save
 * keys_draw.c    everything drawn on the screen
 */
#pragma once

#include <furi.h>
#include <gui/gui.h>
#include <input/input.h>
#include <storage/storage.h>

#define KEYS_RINGS    4
#define KEYS_SLOTS    5
#define KEYS_NAME_LEN 24 // ring name, terminator included
#define KEYS_PATH_LEN 256 // bound path, terminator included; paths live on the heap only

// Slot order, the same as the fields of a keys.txt line
typedef enum {
    KeysSlotUp,
    KeysSlotDown,
    KeysSlotLeft,
    KeysSlotRight,
    KeysSlotOk,
} KeysSlot;

typedef enum {
    KeysKindIr,
    KeysKindSub,
    KeysKindNfc,
    KeysKindRfid,
    KeysKindIbtn,
    KeysKindCount, // also "not one of the five kinds"
} KeysKind;

typedef struct {
    const char* ext; // ".ir"
    const char* app_path; // the firmware app that opens this kind
    const char* app_name; // shown when that app is not installed
} KeysKindInfo;

extern const KeysKindInfo keys_kinds[KeysKindCount];

typedef struct {
    char name[KEYS_NAME_LEN];
    char* path[KEYS_SLOTS]; // heap string, NULL = empty slot; always a valid binding
} KeysRing;

typedef enum {
    KeysLoadOk, // keys.txt read
    KeysLoadNew, // no keys.txt yet: default rings
    KeysLoadError, // keys.txt is there and could not be read: default rings, do not save
} KeysLoad;

typedef enum {
    KeysScreenRing,
    KeysScreenMenu,
    KeysScreenNotice,
} KeysScreen;

typedef enum {
    KeysMenuAssign, // Replace / Clear / Cancel
    KeysMenuGone, // the bound file no longer exists
    KeysMenuCount,
} KeysMenu;

enum {
    KeysAssignReplace,
    KeysAssignClear,
    KeysAssignCancel,
};

enum {
    KeysGoneClear,
    KeysGoneKeep,
};

#define KEYS_MENU_MAX_ITEMS 3

typedef struct {
    const char* title; // NULL: the name of the button
    uint8_t count;
    const char* items[KEYS_MENU_MAX_ITEMS];
} KeysMenuInfo;

extern const KeysMenuInfo keys_menus[KeysMenuCount];

// What the screen shows. The app thread writes it with the mutex held and may
// read it freely; the GUI thread only reads it, with the mutex held.
typedef struct {
    KeysRing rings[KEYS_RINGS];
    uint8_t ring; // current ring, 0-based
    int8_t pressed; // slot being held down, -1 for none
    KeysScreen screen;
    KeysMenu menu;
    uint8_t menu_slot;
    uint8_t menu_sel;
    const char* notice_title; // string literals
    const char* notice_detail;
} KeysModel;

typedef struct {
    KeysModel model;
    FuriMutex* mutex;
    FuriMessageQueue* input_queue;
    ViewPort* view_port;
    Gui* gui;
    Storage* storage;
    uint32_t notice_until; // tick at which a notice closes by itself
    bool can_save; // false after KeysLoadError, so a file we could not read is never overwritten
    bool running;
} KeysApp;

/* keys_store.c */

/** Kind of a file by its extension (case-insensitive), KeysKindCount if none of the five. */
KeysKind keys_kind_of(const char* path);

/** True if the path can be bound: absolute, shorter than KEYS_PATH_LEN, no '|', one of the five kinds. */
bool keys_path_valid(const char* path);

/** The file name inside a path: what follows the last '/'. */
const char* keys_file_name(const char* path);

/** Fill rings (zeroed, or holding paths this module allocated) from keys.txt, or with defaults. */
KeysLoad keys_store_load(Storage* storage, KeysRing* rings);

/** Write every ring to keys.txt (temp file, then rename). False if anything failed. */
bool keys_store_save(Storage* storage, const KeysRing* rings);

/** Free every bound path. */
void keys_store_free(KeysRing* rings);

/* keys_draw.c */

void keys_draw_callback(Canvas* canvas, void* context);
