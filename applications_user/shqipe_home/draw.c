/*
 * Everything Home draws. The draw callback runs on the GUI thread and reads only
 * Home.view (a copy made under the mutex), never the card.
 * The coordinates are the same as in brand/gen/mockups.py and mockups_home.py.
 */

#include "home.h"

#include <gui/elements.h>
#include <assets_icons.h>
#include "shqipe_home_icons.h"
#include "rail_glyphs.h"

#define TILE_W       21
#define TILE_H       18
#define GRID_X       1
#define GRID_Y       13
#define GRID_PITCH_Y 19

#define LINE_W       124 // widest centred line: 2 px stay free at each side
#define FOOTER_LEN   56
#define TIP_PARTS    4 // a tip of 42 characters needs two lines, three with wide letters
#define ROW_H        10
#define ROW_Y        13
#define ROW_TEXT_W   118
#define ROW_CHECK_W  107 // text width of a row that carries the check mark
#define CHECK_X      114
#define SEP_GAP      7 // blank pixels between a heading and its two rules
#define OVERLAY_X    79 // right half: the names of the letter's first apps stay readable
#define OVERLAY_Y    16
#define OVERLAY_W    40
#define OVERLAY_H    33

/* ------------------------------------------------------------ text */

// Shortens text in place with "..." until it is at most max_w pixels in the current font
static void text_fit(Canvas* canvas, char* text, size_t size, size_t max_w) {
    if(canvas_string_width(canvas, text) <= max_w) return;
    size_t n = strlen(text);
    while(n > 0) {
        n--;
        if(n + 4 > size) continue;
        strlcpy(text + n, "...", size - n);
        if(canvas_string_width(canvas, text) <= max_w) return;
    }
    text[0] = '\0';
}

// One centred line, never wider than LINE_W. Shortens the caller's buffer.
static void draw_fitted_centred(Canvas* canvas, int32_t y, char* text, size_t size) {
    text_fit(canvas, text, size, LINE_W);
    canvas_draw_str_aligned(canvas, 64, y, AlignCenter, AlignBottom, text);
}

static void draw_line_centred(Canvas* canvas, int32_t y, const char* text) {
    char line[FOOTER_LEN];
    strlcpy(line, text, sizeof(line));
    draw_fitted_centred(canvas, y, line, sizeof(line));
}

/* ------------------------------------------------------------ grid */

static void draw_status(Canvas* canvas, const HomeState* s) {
    canvas_set_font(canvas, FontSecondary);
    char buf[16];
    snprintf(buf, sizeof(buf), "%02u:%02u", s->now.hour, s->now.minute);
    canvas_draw_str(canvas, 1, 8, buf);
    canvas_draw_icon(canvas, 59, 0, &I_eagle_10px);
    snprintf(buf, sizeof(buf), "%u%%", s->battery);
    uint16_t w = canvas_string_width(canvas, buf);
    canvas_draw_str(canvas, 127 - w, 8, buf);
    int32_t x = 127 - w - 2;
    if(s->charging) {
        x -= 9;
        canvas_draw_icon(canvas, x, 0, &I_Charging_lightning_9x10);
    }
    if(s->bt_on) {
        x -= 7;
        canvas_draw_icon(canvas, x, 0, &I_Bluetooth_Idle_5x8);
    }
    canvas_draw_line(canvas, 0, 10, 127, 10);
}

static void draw_tiles(Canvas* canvas, const Home* app, const HomeState* s) {
    for(uint8_t i = 0; i < TILE_COUNT; i++) {
        int32_t x = GRID_X + (i % GRID_COLS) * TILE_W;
        int32_t y = GRID_Y + (i / GRID_COLS) * GRID_PITCH_Y;
        int32_t ix = x + (TILE_W - 14) / 2;
        int32_t iy = y + (TILE_H - 14) / 2;
        if(i != s->tile) {
            canvas_draw_icon(canvas, ix, iy, tiles[i].icon);
            continue;
        }
        // selected: solid rounded box, icon drawn in white
        canvas_draw_rbox(canvas, x, y, TILE_W, TILE_H, 3);
        canvas_set_color(canvas, ColorWhite);
        if(app->anim && app->anim_tile == i) {
            canvas_draw_icon_animation(canvas, ix, iy, app->anim);
        } else {
            canvas_draw_icon(canvas, ix, iy, tiles[i].icon);
        }
        canvas_set_color(canvas, ColorBlack);
    }
}

// Writes as many whole words of rest as fit the line, with "..." where the tip goes on
// before or after them. Returns how many characters of rest are in the line.
static size_t tip_fill(Canvas* canvas, const char* rest, bool lead, char* out, size_t size) {
    const char* dots = lead ? "..." : "";
    snprintf(out, size, "%s%s", dots, rest);
    if(canvas_string_width(canvas, out) <= LINE_W) return strlen(rest);
    for(size_t i = strlen(rest); i > 0; i--) {
        if(rest[i] != ' ') continue;
        snprintf(out, size, "%s%.*s...", dots, (int)i, rest);
        if(canvas_string_width(canvas, out) <= LINE_W) return i;
    }
    snprintf(out, size, "%s%s", dots, rest); // one word wider than the line: it gets shortened
    return strlen(rest);
}

// A tip wider than the line is shown in parts, cut between words:
// "start...", "...middle...", "...end". False when the tip has no part `index`.
static bool tip_part(Canvas* canvas, const char* tip, size_t index, char* out, size_t size) {
    const char* rest = tip;
    for(size_t part = 0; *rest; part++) {
        rest += tip_fill(canvas, rest, rest != tip, out, size);
        if(part == index) return true;
        while(*rest == ' ') rest++;
    }
    return false;
}

// What the footer of the grid can say, in the order it says it
enum {
    SlotTitle,
    SlotDate,
    SlotFree,
    SlotBackup,
    SlotFind, // said last, after the tip
    SlotTip, // and SlotTip + 1 ... for the further parts of a long tip
    SlotCount = SlotTip + TIP_PARTS,
};

// The daily card: every DAILY_TICKS the footer moves on to the next thing it has to say.
// False means "show the tile title", which is also what comes first after a key press.
static bool daily_line(Canvas* canvas, const HomeState* s, char* out, size_t size) {
    uint8_t slots[SlotCount];
    size_t n = 0;
    slots[n++] = SlotTitle;
    slots[n++] = SlotDate;
    if(s->daily.sd_free_mb) slots[n++] = SlotFree;
    if(s->daily.backup != BackupUnread) slots[n++] = SlotBackup;
    for(size_t part = 0; part < TIP_PARTS; part++) {
        if(!tip_part(canvas, s->daily.tip, part, out, size)) break;
        slots[n++] = (uint8_t)(SlotTip + part);
    }
    slots[n++] = SlotFind;
    uint8_t slot = slots[(s->idle_ticks / DAILY_TICKS) % n];
    switch(slot) {
    case SlotTitle:
        return false;
    case SlotDate:
        daily_date_text(&s->now, out, size);
        return true;
    case SlotFree:
        return daily_free_text(&s->daily, out, size);
    case SlotBackup:
        return daily_backup_text(&s->daily, &s->now, out, size);
    case SlotFind:
        strlcpy(out, "Hold OK: find any app", size);
        return true;
    default:
        return tip_part(canvas, s->daily.tip, slot - SlotTip, out, size);
    }
}

// One centred footer line when there is something to say: toast, national day, warning,
// daily card. On a national day the banner takes turns with the title, as before.
static bool grid_footer_line(Canvas* canvas, const HomeState* s, char* out, size_t size) {
    const char* banner = banner_today(&s->now);
    const char* fixed = NULL;
    if(s->toast_on) {
        fixed = s->toast;
    } else if(banner && (s->ticks / 12) % 2) {
        fixed = banner;
    } else if(!s->catalog_ok && s->tile != TILE_FAV) {
        fixed = "Catalog missing: run fz catalog";
    }
    if(fixed) {
        strlcpy(out, fixed, size);
        return true;
    }
    return banner ? false : daily_line(canvas, s, out, size);
}

// Title of the selected tile on the left, how much is in it on the right
static void draw_grid_title(Canvas* canvas, const HomeState* s) {
    const char* title = tiles[s->tile].title;
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 62, title);
    uint16_t title_w = canvas_string_width(canvas, title);
    canvas_set_font(canvas, FontSecondary);
    char right[24] = "";
    uint16_t n = s->tile_count[s->tile];
    if(strcmp(tiles[s->tile].key, "settings") == 0 && s->daily.sd_free_mb) {
        snprintf(
            right,
            sizeof(right),
            "%lu.%lu GB free",
            (unsigned long)(s->daily.sd_free_mb / 1024),
            (unsigned long)((s->daily.sd_free_mb % 1024) * 10 / 1024));
    } else if(n) {
        snprintf(right, sizeof(right), "%u %s", n, n == 1 ? "app" : "apps");
        // too wide next to a long title: keep only the number
        if(title_w + 4 + canvas_string_width(canvas, right) > LINE_W) {
            snprintf(right, sizeof(right), "%u", n);
        }
    }
    canvas_draw_str_aligned(canvas, 126, 62, AlignRight, AlignBottom, right);
}

static void draw_grid(Canvas* canvas, const Home* app, const HomeState* s) {
    draw_status(canvas, s);
    draw_tiles(canvas, app, s);
    char line[FOOTER_LEN];
    canvas_set_font(canvas, FontSecondary);
    if(grid_footer_line(canvas, s, line, sizeof(line))) {
        draw_fitted_centred(canvas, 62, line, sizeof(line));
    } else {
        draw_grid_title(canvas, s);
    }
}

/* ------------------------------------------------------------ list */

static void draw_list_header(Canvas* canvas, const HomeState* s) {
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 1, 9, list_title(s));
    canvas_set_font(canvas, FontSecondary);
    if(s->count) {
        char pos[16];
        snprintf(pos, sizeof(pos), "%u/%u", (unsigned)(s->sel + 1), (unsigned)s->count);
        canvas_draw_str_aligned(canvas, 127, 9, AlignRight, AlignBottom, pos);
    }
    canvas_draw_line(canvas, 0, 11, 127, 11);
}

// Small check mark, 7 x 6: this app passed the launch test on this device
static void draw_check(Canvas* canvas, int32_t x, int32_t y) {
    for(int32_t i = 0; i < 2; i++) {
        canvas_draw_line(canvas, x, y + 2 + i, x + 2, y + 4 + i);
        canvas_draw_line(canvas, x + 2, y + 4 + i, x + 6, y + i);
    }
}

// A heading between two rules, e.g. "Recent" or a protocol of My Things
static void draw_separator(Canvas* canvas, int32_t y, const char* text) {
    char label[NAME_LEN];
    strlcpy(label, text, sizeof(label));
    text_fit(canvas, label, sizeof(label), LINE_W - 8);
    int32_t w = canvas_string_width(canvas, label);
    int32_t left = 62 - w / 2;
    canvas_draw_str(canvas, left, y + 8, label);
    if(left - SEP_GAP - 1 < 4 + 5) return; // no room for rules beside a long heading
    canvas_draw_line(canvas, 4, y + 5, left - SEP_GAP - 1, y + 5);
    canvas_draw_line(canvas, left + w + SEP_GAP, y + 5, 120, y + 5);
}

static void draw_row(Canvas* canvas, const HomeState* s, size_t r) {
    int32_t y = ROW_Y + (int32_t)r * ROW_H;
    bool selected = (s->top + r == s->sel);
    if(s->row_sep[r]) {
        draw_separator(canvas, y, s->row_names[r]);
        return;
    }
    char label[NAME_LEN + 8];
    if(selected && strcmp(s->current.path, PATH_AUTOSTART) == 0) {
        snprintf(label, sizeof(label), "%s: %s", s->row_names[r], s->autostart_on ? "On" : "Off");
    } else {
        strlcpy(label, s->row_names[r], sizeof(label));
    }
    if(selected) {
        canvas_draw_rbox(canvas, 0, y, 123, ROW_H, 1);
        canvas_set_color(canvas, ColorWhite);
    }
    text_fit(canvas, label, sizeof(label), s->row_tested[r] ? ROW_CHECK_W : ROW_TEXT_W);
    canvas_draw_str(canvas, 3, y + 8, label);
    if(s->row_tested[r]) draw_check(canvas, CHECK_X, y + 2);
    canvas_set_color(canvas, ColorBlack);
}

static void draw_two_lines(Canvas* canvas, const char* first, const char* second) {
    draw_line_centred(canvas, 30, first);
    if(second) draw_line_centred(canvas, 41, second);
}

// What an empty list says instead of rows
static void draw_list_empty(Canvas* canvas, const HomeState* s) {
    if(s->phase == ListLoading) {
        draw_two_lines(canvas, "Loading...", NULL);
    } else if(s->phase == ListError) {
        draw_two_lines(
            canvas, "Cannot read list", s->kind == ListThings ? "Hold Right to scan again" : "Check SD card files");
    } else if(s->kind == ListFavorites) {
        draw_two_lines(canvas, "Hold OK on any app", "to pin it here");
    } else if(s->kind == ListThings) {
        draw_two_lines(canvas, "No saved files found", "Hold Right to scan again");
    } else {
        draw_two_lines(canvas, s->catalog_ok ? "No apps here" : "Catalog missing", NULL);
    }
}

static void draw_scanning(Canvas* canvas, const HomeState* s) {
    char found[32];
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 31, AlignCenter, AlignBottom, "Scanning...");
    canvas_set_font(canvas, FontSecondary);
    const char* noun = s->scan_found == 1 ? "file" : "files";
    snprintf(found, sizeof(found), "%u %s so far", s->scan_found, noun);
    draw_fitted_centred(canvas, 43, found, sizeof(found));
}

// The rail letter in a box over the right half of the list
static void draw_overlay(Canvas* canvas, char letter) {
    size_t glyph = letter == '#' ? 0 : (size_t)(letter - 'A' + 1);
    if(glyph >= RAIL_LETTERS) return;
    canvas_set_color(canvas, ColorWhite);
    canvas_draw_rbox(canvas, OVERLAY_X - 1, OVERLAY_Y - 1, OVERLAY_W + 2, OVERLAY_H + 2, 4);
    canvas_set_color(canvas, ColorBlack);
    canvas_draw_rbox(canvas, OVERLAY_X, OVERLAY_Y, OVERLAY_W, OVERLAY_H, 3);
    canvas_set_color(canvas, ColorWhite);
    canvas_draw_xbm(
        canvas,
        OVERLAY_X + (OVERLAY_W - RAIL_GLYPH_W) / 2,
        OVERLAY_Y + (OVERLAY_H - RAIL_GLYPH_H + 1) / 2,
        RAIL_GLYPH_W,
        RAIL_GLYPH_H,
        rail_glyphs[glyph]);
    canvas_set_color(canvas, ColorBlack);
}

// Toast, then a hint (how to pin, how to cancel), else the description of the selected row
static void draw_list_footer(Canvas* canvas, const HomeState* s) {
    canvas_draw_line(canvas, 0, 54, 127, 54);
    const char* line = s->toast_on ? s->toast : s->hint;
    if(line) {
        draw_line_centred(canvas, 63, line);
    } else if(s->current.desc[0]) {
        FuriString* d = furi_string_alloc_set(s->current.desc);
        elements_scrollable_text_line(canvas, 1, 63, 126, d, s->marquee, false);
        furi_string_free(d);
    }
}

static void draw_list(Canvas* canvas, const HomeState* s) {
    draw_list_header(canvas, s);
    if(s->phase == ListScanning) {
        draw_scanning(canvas, s);
    } else if(s->count == 0) {
        draw_list_empty(canvas, s);
    }
    for(size_t r = 0; r < LIST_ROWS && s->top + r < s->count; r++) draw_row(canvas, s, r);
    if(s->count > LIST_ROWS) elements_scrollbar_pos(canvas, 127, ROW_Y, 40, s->sel, s->count);
    if(s->overlay) draw_overlay(canvas, s->overlay);
    draw_list_footer(canvas, s);
}

/* ------------------------------------------------------------ callback */

void home_draw(Canvas* canvas, void* context) {
    Home* app = context;
    furi_mutex_acquire(app->mutex, FuriWaitForever);
    const HomeState* s = &app->view;
    canvas_clear(canvas);
    canvas_set_color(canvas, ColorBlack);
    if(s->screen == ScreenGrid) {
        draw_grid(canvas, app, s);
    } else {
        draw_list(canvas, s);
    }
    furi_mutex_release(app->mutex);
}
