/*
 * The status line (clock, battery, Bluetooth), the national-day banner and the daily
 * card of the grid: date, free space on the card, age of the last backup, tip of the day.
 *
 * What comes from the card is read once by a low-priority worker, so neither the
 * app thread nor the GUI waits for it (free space can take seconds on a large card).
 *   last_backup.txt   YYYY-MM-DD, written by `fz backup`
 *   tips.txt          one tip per line, at most 42 characters; '#' starts a comment
 */

#include "home.h"

#define DAILY_STACK 2048

struct DailyJob {
    Storage* storage;
    FuriThread* thread;
    volatile bool done; // set by the worker as its last step
    uint16_t day_of_year;
    Daily result; // read by the app thread after the join
};

/* ------------------------------------------------------------ status */

void status_update(Home* app) {
    HomeState* s = &app->s;
    furi_hal_rtc_get_datetime(&s->now);
    s->battery = furi_hal_power_get_pct();
    s->charging = furi_hal_power_is_charging();
    s->bt_on = furi_hal_bt_is_active();
}

// National days. Every text is measured to fit 124 px in FontSecondary.
const char* banner_today(const DateTime* d) {
    if(d->month == 11 && d->day == 28) return "Independence Day, Albania"; // 1912, also Flag Day
    if(d->month == 11 && d->day == 29) return "Liberation Day, Albania"; // 1944
    if(d->month == 2 && d->day == 17) return "Independence Day, Kosova"; // 2008
    return NULL;
}

/* ------------------------------------------------------------ dates */

// Days since 1970-01-01 of a calendar date
static int32_t date_days(int32_t y, int32_t m, int32_t d) {
    y -= m <= 2;
    int32_t era = (y >= 0 ? y : y - 399) / 400;
    int32_t yoe = y - era * 400;
    int32_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static int32_t days_of(const DateTime* d) {
    return date_days(d->year, d->month, d->day);
}

// e.g. "Mon 14 Dec". The weekday is worked out from the date, not taken from the clock chip.
void daily_date_text(const DateTime* now, char* out, size_t size) {
    static const char* const days[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    static const char* const months[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    uint8_t month = now->month >= 1 && now->month <= 12 ? now->month : 1;
    int32_t weekday = (days_of(now) % 7 + 10) % 7; // 1970-01-01 was a Thursday
    snprintf(out, size, "%s %u %s", days[weekday], now->day, months[month - 1]);
}

bool daily_free_text(const Daily* daily, char* out, size_t size) {
    if(!daily->sd_free_mb) return false;
    snprintf(
        out,
        size,
        "Card: %lu.%lu GB free",
        (unsigned long)(daily->sd_free_mb / 1024),
        (unsigned long)((daily->sd_free_mb % 1024) * 10 / 1024));
    return true;
}

// "Backup: never", "Backup: today", "Backup: 3 days ago"
bool daily_backup_text(const Daily* daily, const DateTime* now, char* out, size_t size) {
    if(daily->backup == BackupUnread) return false;
    if(daily->backup == BackupNever) {
        strlcpy(out, "Backup: never", size);
        return true;
    }
    if(daily->backup == BackupUnclear) {
        strlcpy(out, "Backup: date not clear", size);
        return true;
    }
    int32_t age =
        days_of(now) - date_days(daily->backup_year, daily->backup_month, daily->backup_day);
    if(age < 0) { // the stamp is ahead of the clock: show it as it is
        unsigned y = daily->backup_year, m = daily->backup_month, d = daily->backup_day;
        snprintf(out, size, "Backup: %04u-%02u-%02u", y, m, d);
    } else if(age == 0) {
        strlcpy(out, "Backup: today", size);
    } else {
        snprintf(out, size, "Backup: %ld %s ago", (long)age, age == 1 ? "day" : "days");
    }
    return true;
}

/* ------------------------------------------------------------ worker */

// Reads `count` digits. False when one of them is something else (also the end of the text).
static bool digits_read(const char* text, size_t count, unsigned* value) {
    *value = 0;
    for(size_t i = 0; i < count; i++) {
        if(text[i] < '0' || text[i] > '9') return false;
        *value = *value * 10 + (unsigned)(text[i] - '0');
    }
    return true;
}

// "YYYY-MM-DD" at the start of the text, a date of this century
static bool stamp_parse(const char* text, Daily* daily) {
    unsigned y, m, d;
    if(!digits_read(text, 4, &y) || text[4] != '-') return false;
    if(!digits_read(text + 5, 2, &m) || text[7] != '-') return false;
    if(!digits_read(text + 8, 2, &d)) return false;
    if(y < 2000 || y > 2099 || m < 1 || m > 12 || d < 1 || d > 31) return false;
    daily->backup_year = (uint16_t)y;
    daily->backup_month = (uint8_t)m;
    daily->backup_day = (uint8_t)d;
    return true;
}

static void daily_read_backup(DailyJob* job) {
    Daily* daily = &job->result;
    File* file = storage_file_alloc(job->storage);
    if(storage_file_open(file, BACKUP_FILE, FSAM_READ, FSOM_OPEN_EXISTING)) {
        char text[16];
        size_t got = storage_file_read(file, text, sizeof(text) - 1);
        text[got] = '\0';
        daily->backup = stamp_parse(text, daily) ? BackupDated : BackupUnclear;
    } else if(storage_file_get_error(file) == FSE_NOT_EXIST) {
        daily->backup = BackupNever;
    }
    storage_file_close(file);
    storage_file_free(file);
}

typedef struct {
    size_t lines; // tips met so far
    size_t want; // the tip to copy
    size_t len;
    bool text; // the line has something on it
    bool comment;
    char* out;
} TipScan;

static void tip_feed(TipScan* scan, char c) {
    if(c == '\n') {
        if(scan->text && !scan->comment) scan->lines++;
        scan->text = false;
        scan->comment = false;
        return;
    }
    if(c == '\r') return;
    if(!scan->text) {
        scan->text = true;
        scan->comment = c == '#';
    }
    bool wanted = scan->out && !scan->comment && scan->lines == scan->want;
    if(wanted && c >= ' ' && c <= '~' && scan->len < TIP_LEN) scan->out[scan->len++] = c;
}

// Walks the tips. Returns how many there are; copies tip number `want` when out is given.
static size_t tips_walk(File* file, size_t want, char* out) {
    TipScan scan = {.want = want, .out = out};
    char buf[64];
    size_t got;
    while((got = storage_file_read(file, buf, sizeof(buf))) > 0) {
        for(size_t i = 0; i < got; i++) tip_feed(&scan, buf[i]);
    }
    tip_feed(&scan, '\n');
    if(out) out[scan.len] = '\0';
    return scan.lines;
}

// Tip of the day: line number = day of the year modulo the number of tips
static void daily_read_tip(DailyJob* job) {
    File* file = storage_file_alloc(job->storage);
    if(storage_file_open(file, TIPS_FILE, FSAM_READ, FSOM_OPEN_EXISTING)) {
        size_t count = tips_walk(file, 0, NULL);
        if(count && storage_file_seek(file, 0, true)) {
            tips_walk(file, job->day_of_year % count, job->result.tip);
        }
    }
    storage_file_close(file);
    storage_file_free(file);
}

static void daily_read_free(DailyJob* job) {
    uint64_t total = 0, free_bytes = 0;
    if(storage_common_fs_info(job->storage, STORAGE_EXT_PATH_PREFIX, &total, &free_bytes) !=
       FSE_OK) {
        return;
    }
    uint32_t mb = (uint32_t)(free_bytes / (1024 * 1024));
    job->result.sd_free_mb = mb ? mb : 1;
}

static int32_t daily_worker(void* context) {
    DailyJob* job = context;
    daily_read_backup(job);
    daily_read_tip(job);
    daily_read_free(job); // last: the slow one
    job->done = true;
    return 0;
}

/* ------------------------------------------------------------ app thread */

void daily_start(Home* app) {
    if(app->daily_job) return;
    const DateTime* now = &app->s.now;
    DailyJob* job = malloc(sizeof(DailyJob));
    memset(job, 0, sizeof(DailyJob));
    job->storage = app->storage;
    job->day_of_year = (uint16_t)(days_of(now) - date_days(now->year, 1, 1) + 1);
    job->thread = furi_thread_alloc_ex("ShqipeHomeDaily", DAILY_STACK, daily_worker, job);
    furi_thread_set_priority(job->thread, FuriThreadPriorityLow);
    app->daily_job = job;
    app->daily_day = now->day;
    furi_thread_start(job->thread);
}

static void daily_join(Home* app, bool keep) {
    DailyJob* job = app->daily_job;
    furi_thread_join(job->thread);
    furi_thread_free(job->thread);
    if(keep) app->s.daily = job->result;
    free(job);
    app->daily_job = NULL;
}

// Called from the event loop: takes the worker's result, reads again on a new day
void daily_poll(Home* app) {
    if(app->daily_job) {
        if(app->daily_job->done) daily_join(app, true);
    } else if(app->s.screen == ScreenGrid && app->s.now.day != app->daily_day) {
        daily_start(app);
    }
}

void daily_stop(Home* app) {
    if(app->daily_job) daily_join(app, false);
}
