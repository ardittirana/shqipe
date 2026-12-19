/*
 * Quick Keys storage: /ext/apps_data/shqipe_keys/keys.txt
 *
 * Plain text, meant to be edited on the laptop too. One line per ring, 4 rings:
 *
 *     name|up|down|left|right|ok
 *
 *   name     the ring's name, up to 23 characters (a longer one is cut, an empty
 *            one becomes "Ring 1".."Ring 4"). Rename a ring by editing it here.
 *   up..ok   the full path of the file bound to that button, or nothing for an
 *            empty slot. A path is kept only if it starts with "/", is shorter
 *            than 256 characters and ends in .ir, .sub, .nfc, .rfid or .ibtn
 *            (any letter case); anything else counts as an empty slot.
 *
 * Example: ring 1 renamed, with Up, Left and OK bound; ring 2 renamed, empty:
 *
 *     # Quick Keys: name|up|down|left|right|ok
 *     Home|/ext/infrared/Samsung TV.ir||/ext/subghz/Garage door.sub||/ext/nfc/Office.nfc
 *     Work|||||
 *     Ring 3|||||
 *     Ring 4|||||
 *
 * Rules:
 *   - empty lines and lines that start with "#" are skipped; the rings are the
 *     first four lines that remain, in order. Later lines are ignored.
 *   - missing lines and missing fields mean "default name" and "empty slot".
 *   - line ends may be LF or CR LF; a UTF-8 byte order mark is skipped.
 *   - "|" cannot be part of a name or of a path.
 *   - the app rewrites the whole file whenever a slot changes, so comments
 *     other than its own first line are not kept, and an unusable path is dropped.
 *
 * Saving writes keys.tmp next to it and then renames it over keys.txt. The
 * firmware's rename removes the old file first, so a cut between the two steps
 * leaves only a complete keys.tmp: loading takes that file when keys.txt is gone.
 */

#include "shqipe_keys.h"

#define TAG "QuickKeys"

#define KEYS_DATA_ROOT EXT_PATH("apps_data")
#define KEYS_DIR       KEYS_DATA_ROOT "/shqipe_keys"
#define KEYS_FILE      KEYS_DIR "/keys.txt"
#define KEYS_TMP       KEYS_DIR "/keys.tmp"
#define KEYS_HEADER    "# Quick Keys: name|up|down|left|right|ok\n"
// Four full lines are 4 * (23 + 5 * 255 + 6) = 5216 bytes; a normal file is about 1.5 KB
#define KEYS_FILE_MAX  (8 * 1024)

const KeysKindInfo keys_kinds[KeysKindCount] = {
    [KeysKindIr] = {".ir", EXT_PATH("apps/Infrared/infrared.fap"), "Infrared"},
    [KeysKindSub] = {".sub", EXT_PATH("apps/Sub-GHz/subghz.fap"), "Sub-GHz"},
    [KeysKindNfc] = {".nfc", EXT_PATH("apps/NFC/nfc.fap"), "NFC"},
    [KeysKindRfid] = {".rfid", EXT_PATH("apps/RFID/lfrfid.fap"), "RFID"},
    [KeysKindIbtn] = {".ibtn", EXT_PATH("apps/iButton/ibutton.fap"), "iButton"},
};

const char* keys_file_name(const char* path) {
    const char* slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

KeysKind keys_kind_of(const char* path) {
    const char* dot = strrchr(keys_file_name(path), '.');
    if(dot) {
        for(size_t k = 0; k < KeysKindCount; k++) {
            if(strcasecmp(dot, keys_kinds[k].ext) == 0) return (KeysKind)k;
        }
    }
    return KeysKindCount;
}

bool keys_path_valid(const char* path) {
    return path[0] == '/' && strnlen(path, KEYS_PATH_LEN) < KEYS_PATH_LEN && !strchr(path, '|') &&
           keys_kind_of(path) != KeysKindCount;
}

void keys_store_free(KeysRing* rings) {
    for(size_t r = 0; r < KEYS_RINGS; r++) {
        for(size_t s = 0; s < KEYS_SLOTS; s++) {
            free(rings[r].path[s]);
            rings[r].path[s] = NULL;
        }
    }
}

static void keys_store_defaults(KeysRing* rings) {
    keys_store_free(rings);
    for(size_t r = 0; r < KEYS_RINGS; r++) {
        snprintf(rings[r].name, KEYS_NAME_LEN, "Ring %u", (unsigned)(r + 1));
    }
}

// One line, already cut at its end: name|up|down|left|right|ok
static void keys_parse_line(char* line, KeysRing* ring) {
    char* field = line;
    for(size_t f = 0; f <= KEYS_SLOTS && field; f++) {
        char* bar = strchr(field, '|');
        if(bar) *bar = '\0';
        if(f == 0) {
            if(field[0]) strlcpy(ring->name, field, KEYS_NAME_LEN);
        } else if(keys_path_valid(field)) {
            ring->path[f - 1] = strdup(field);
        }
        field = bar ? bar + 1 : NULL;
    }
}

// The whole file, terminated. Cuts it into lines in place.
static void keys_parse(char* text, KeysRing* rings) {
    if(strncmp(text, "\xEF\xBB\xBF", 3) == 0) text += 3;
    size_t ring = 0;
    char* line = text;
    while(line && ring < KEYS_RINGS) {
        char* next = strchr(line, '\n');
        if(next) *next++ = '\0';
        size_t len = strlen(line);
        if(len && line[len - 1] == '\r') line[--len] = '\0';
        if(len && line[0] != '#') keys_parse_line(line, &rings[ring++]);
        line = next;
    }
}

KeysLoad keys_store_load(Storage* storage, KeysRing* rings) {
    keys_store_defaults(rings);

    if(!storage_file_exists(storage, KEYS_FILE)) {
        if(!storage_file_exists(storage, KEYS_TMP)) return KeysLoadNew;
        // a save was cut after the old keys.txt was removed: keys.tmp is the complete new one
        if(storage_common_rename(storage, KEYS_TMP, KEYS_FILE) != FSE_OK) return KeysLoadError;
    }

    KeysLoad result = KeysLoadError;
    File* file = storage_file_alloc(storage);
    if(storage_file_open(file, KEYS_FILE, FSAM_READ, FSOM_OPEN_EXISTING)) {
        uint64_t size = storage_file_size(file);
        bool cut = size > KEYS_FILE_MAX;
        size_t want = cut ? KEYS_FILE_MAX : (size_t)size;
        char* text = malloc(want + 1);
        if(storage_file_read(file, text, want) == want) {
            text[want] = '\0';
            if(cut) {
                // far larger than anything this app writes: never parse half a line
                char* last = strrchr(text, '\n');
                if(last) {
                    *last = '\0';
                } else {
                    text[0] = '\0';
                }
            }
            keys_parse(text, rings);
            result = KeysLoadOk;
        }
        free(text);
        if(!storage_file_close(file)) FURI_LOG_W(TAG, "keys.txt: close after read failed");
    }
    storage_file_free(file);
    return result;
}

bool keys_store_save(Storage* storage, const KeysRing* rings) {
    if(!storage_simply_mkdir(storage, KEYS_DATA_ROOT) || !storage_simply_mkdir(storage, KEYS_DIR)) {
        return false;
    }

    FuriString* text = furi_string_alloc_set_str(KEYS_HEADER);
    for(size_t r = 0; r < KEYS_RINGS; r++) {
        furi_string_cat_str(text, rings[r].name);
        for(size_t s = 0; s < KEYS_SLOTS; s++) {
            furi_string_push_back(text, '|');
            if(rings[r].path[s]) furi_string_cat_str(text, rings[r].path[s]);
        }
        furi_string_push_back(text, '\n');
    }

    bool written = false;
    File* file = storage_file_alloc(storage);
    if(storage_file_open(file, KEYS_TMP, FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
        size_t size = furi_string_size(text);
        written = storage_file_write(file, furi_string_get_cstr(text), size) == size;
        if(!storage_file_close(file)) written = false;
    }
    storage_file_free(file);
    furi_string_free(text);

    if(!written) {
        // half a temp file must never be taken for a complete one by the next load
        if(storage_file_exists(storage, KEYS_TMP) &&
           storage_common_remove(storage, KEYS_TMP) != FSE_OK) {
            FURI_LOG_W(TAG, "keys.tmp: could not remove after a failed write");
        }
        return false;
    }
    // On failure keys.tmp stays: if keys.txt is already gone it is the only copy
    return storage_common_rename(storage, KEYS_TMP, KEYS_FILE) == FSE_OK;
}
