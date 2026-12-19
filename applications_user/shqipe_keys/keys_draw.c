/*
 * Quick Keys: everything drawn on the 128x64 screen.
 *
 * Every number here is mirrored in brand/gen/mockups_keys.py, which draws the
 * same screens on the laptop with the firmware's fonts. Change both together.
 *
 * Ring screen, row by row (FontSecondary: capitals 7 rows above the baseline,
 * g j p q y 2 rows below it):
 *    0..9   ring name (FontPrimary, baseline 8) and "2/4"
 *   11..22  Up slot      (one line: kind mark + name)
 *   24..41  Left, OK and Right slots (two lines: kind mark above the name)
 *   43..54  Down slot
 *   56..63  hint, baseline 63: its text must not contain g j p q y
 * Rows 10, 23, 42 and 55 and columns 42 and 85 of the middle row stay clear.
 */

#include "shqipe_keys.h"

#include <gui/canvas.h>
#include <gui/icon.h>

#include "shqipe_keys_icons.h"

#define SLOT_RADIUS  2
#define SLOT_LINE_H  12 // height of a one-line slot; taller slots have two lines
#define MARK_GAP     3 // between the kind mark and the name in a one-line slot
#define LABEL_LEN    64 // name shown in a slot or a menu, terminator included
#define TITLE_BASE   8
#define TITLE_MAX_W  100 // ring name; the counter owns the rest of the line
#define HINT_BASE    63
#define MENU_Y       24
#define MENU_ROW_H   10
#define NOTICE_X     6
#define NOTICE_Y     17
#define NOTICE_W     116
#define NOTICE_H     30

typedef struct {
    uint8_t x, y, w, h;
} SlotRect;

static const SlotRect slot_rect[KEYS_SLOTS] = {
    [KeysSlotUp] = {14, 11, 100, 12},
    [KeysSlotDown] = {14, 43, 100, 12},
    [KeysSlotLeft] = {0, 24, 42, 18},
    [KeysSlotRight] = {86, 24, 42, 18},
    [KeysSlotOk] = {43, 24, 42, 18},
};

static const Icon* const kind_mark[KeysKindCount] = {
    [KeysKindIr] = &I_kind_ir_7x5,
    [KeysKindSub] = &I_kind_sub_11x5,
    [KeysKindNfc] = &I_kind_nfc_12x5,
    [KeysKindRfid] = &I_kind_rfid_15x5,
    [KeysKindIbtn] = &I_kind_key_11x5,
};

static const char* const slot_title[KEYS_SLOTS] = {
    [KeysSlotUp] = "Up button",
    [KeysSlotDown] = "Down button",
    [KeysSlotLeft] = "Left button",
    [KeysSlotRight] = "Right button",
    [KeysSlotOk] = "OK button",
};

const KeysMenuInfo keys_menus[KeysMenuCount] = {
    [KeysMenuAssign] = {NULL, 3, {"Replace", "Clear", "Cancel"}},
    [KeysMenuGone] = {"File is gone", 2, {"Clear slot", "Keep slot"}},
};

static const char ring_hint[] = "Hold: set   Back: exit, hold: next";
static const char menu_hint[] = "OK: choose   Back: cancel";

// Shorten text in place, with an ellipsis, until it is at most max_w pixels wide
// in the current font. size is the size of the buffer that holds text.
static void keys_fit(Canvas* canvas, char* text, size_t size, uint16_t max_w) {
    if(size < 4 || canvas_string_width(canvas, text) <= max_w) return;
    size_t len = strlen(text);
    if(len > size - 4) len = size - 4; // room for "..." and the terminator
    while(len) {
        len--;
        while(len && text[len - 1] == ' ') len--;
        memcpy(&text[len], "...", 4);
        if(canvas_string_width(canvas, text) <= max_w) return;
    }
}

// File name without its extension, cut to the buffer
static void slot_label(const char* path, char* out, size_t size) {
    const char* name = keys_file_name(path);
    const char* dot = strrchr(name, '.');
    size_t len = dot ? (size_t)(dot - name) : strlen(name);
    if(len > size - 1) len = size - 1;
    memcpy(out, name, len);
    out[len] = '\0';
}

static void draw_centered(Canvas* canvas, int32_t baseline, const char* text) {
    canvas_draw_str(canvas, 64 - canvas_string_width(canvas, text) / 2, baseline, text);
}

static void draw_empty_slot(Canvas* canvas, const SlotRect* r, bool pressed) {
    if(!pressed) {
        // faint outline: every second pixel
        for(int32_t i = 0; i < r->w; i += 2) {
            canvas_draw_dot(canvas, r->x + i, r->y);
            canvas_draw_dot(canvas, r->x + r->w - 1 - i, r->y + r->h - 1);
        }
        for(int32_t j = 0; j < r->h; j += 2) {
            canvas_draw_dot(canvas, r->x, r->y + r->h - 1 - j);
            canvas_draw_dot(canvas, r->x + r->w - 1, r->y + j);
        }
    }
    int32_t cx = r->x + r->w / 2;
    int32_t cy = r->y + r->h / 2;
    canvas_draw_line(canvas, cx - 2, cy, cx + 2, cy);
    canvas_draw_line(canvas, cx, cy - 2, cx, cy + 2);
}

static void draw_slot(Canvas* canvas, const SlotRect* r, const char* path, bool pressed) {
    if(pressed) {
        canvas_draw_rbox(canvas, r->x, r->y, r->w, r->h, SLOT_RADIUS);
        canvas_set_color(canvas, ColorWhite);
    }
    KeysKind kind = path ? keys_kind_of(path) : KeysKindCount;
    if(kind == KeysKindCount) {
        draw_empty_slot(canvas, r, pressed);
    } else {
        if(!pressed) canvas_draw_rframe(canvas, r->x, r->y, r->w, r->h, SLOT_RADIUS);
        const Icon* mark = kind_mark[kind];
        int32_t mark_w = icon_get_width(mark);
        char label[LABEL_LEN];
        slot_label(path, label, sizeof(label));
        canvas_set_font(canvas, FontSecondary);
        if(r->h == SLOT_LINE_H) {
            // one line: mark, gap, name, centred as a group
            keys_fit(canvas, label, sizeof(label), r->w - 6 - mark_w - MARK_GAP);
            int32_t group_w = mark_w + MARK_GAP + canvas_string_width(canvas, label);
            int32_t gx = r->x + (r->w - group_w) / 2;
            canvas_draw_icon(canvas, gx, r->y + 3, mark);
            canvas_draw_str(canvas, gx + mark_w + MARK_GAP, r->y + 9, label);
        } else {
            // two lines: mark above, name below, each centred
            keys_fit(canvas, label, sizeof(label), r->w - 4);
            canvas_draw_icon(canvas, r->x + (r->w - mark_w) / 2, r->y + 2, mark);
            canvas_draw_str(
                canvas, r->x + (r->w - canvas_string_width(canvas, label)) / 2, r->y + 15, label);
        }
    }
    canvas_set_color(canvas, ColorBlack);
}

static void draw_ring(Canvas* canvas, const KeysModel* m) {
    const KeysRing* ring = &m->rings[m->ring];

    char title[KEYS_NAME_LEN + 4];
    strlcpy(title, ring->name, sizeof(title));
    canvas_set_font(canvas, FontPrimary);
    keys_fit(canvas, title, sizeof(title), TITLE_MAX_W);
    canvas_draw_str(canvas, 1, TITLE_BASE, title);

    char count[8];
    snprintf(count, sizeof(count), "%u/%u", (unsigned)(m->ring + 1), (unsigned)KEYS_RINGS);
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 127 - canvas_string_width(canvas, count), TITLE_BASE, count);

    for(size_t s = 0; s < KEYS_SLOTS; s++) {
        draw_slot(canvas, &slot_rect[s], ring->path[s], m->pressed == (int8_t)s);
    }

    canvas_set_font(canvas, FontSecondary);
    draw_centered(canvas, HINT_BASE, ring_hint);
}

static void draw_menu(Canvas* canvas, const KeysModel* m) {
    const KeysMenuInfo* menu = &keys_menus[m->menu];
    const char* path = m->rings[m->ring].path[m->menu_slot];

    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 9, menu->title ? menu->title : slot_title[m->menu_slot]);

    canvas_set_font(canvas, FontSecondary);
    if(path) {
        char detail[LABEL_LEN];
        strlcpy(detail, keys_file_name(path), sizeof(detail));
        keys_fit(canvas, detail, sizeof(detail), 124);
        canvas_draw_str(canvas, 2, 19, detail);
    }
    canvas_draw_line(canvas, 0, 22, 127, 22);

    for(size_t i = 0; i < menu->count; i++) {
        int32_t y = MENU_Y + i * MENU_ROW_H;
        if(i == m->menu_sel) {
            canvas_draw_rbox(canvas, 0, y, 128, MENU_ROW_H, 1);
            canvas_set_color(canvas, ColorWhite);
        }
        canvas_draw_str(canvas, 4, y + 8, menu->items[i]);
        canvas_set_color(canvas, ColorBlack);
    }
    draw_centered(canvas, HINT_BASE, menu_hint);
}

static void draw_notice(Canvas* canvas, const KeysModel* m) {
    canvas_draw_rframe(canvas, NOTICE_X, NOTICE_Y, NOTICE_W, NOTICE_H, 3);
    canvas_set_font(canvas, FontPrimary);
    draw_centered(canvas, NOTICE_Y + 13, m->notice_title);
    canvas_set_font(canvas, FontSecondary);
    draw_centered(canvas, NOTICE_Y + 23, m->notice_detail);
}

void keys_draw_callback(Canvas* canvas, void* context) {
    KeysApp* app = context;
    furi_check(furi_mutex_acquire(app->mutex, FuriWaitForever) == FuriStatusOk);
    canvas_clear(canvas);
    canvas_set_color(canvas, ColorBlack);
    switch(app->model.screen) {
    case KeysScreenMenu:
        draw_menu(canvas, &app->model);
        break;
    case KeysScreenNotice:
        draw_notice(canvas, &app->model);
        break;
    case KeysScreenRing:
    default:
        draw_ring(canvas, &app->model);
        break;
    }
    furi_check(furi_mutex_release(app->mutex) == FuriStatusOk);
}
