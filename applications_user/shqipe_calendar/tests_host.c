/*
 * Calendar: laptop test of cal_date.c. The firmware build compiles this file
 * to nothing; only a host build that defines SHQIPE_CALENDAR_HOST_TEST sees it:
 *
 *   gcc -DSHQIPE_CALENDAR_HOST_TEST -Wall -Wextra -Werror cal_date.c tests_host.c -o caltest
 *   ./caltest        (exit code 0 only if every line says ok)
 *
 * The expected values are facts from outside this code (printed calendars,
 * Python's datetime), not numbers copied from its own output.
 */
#ifdef SHQIPE_CALENDAR_HOST_TEST

#include <stdio.h>
#include <string.h>

#include "cal_date.h"

static int checks = 0;
static int failures = 0;

static void check(bool ok, const char* what) {
    checks++;
    if(!ok) failures++;
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

static CalDate date(uint16_t year, uint8_t month, uint8_t day) {
    CalDate d = {year, month, day};
    return d;
}

static bool same(CalDate a, uint16_t year, uint8_t month, uint8_t day) {
    return a.year == year && a.month == month && a.day == day;
}

enum {
    Mon,
    Tue,
    Wed,
    Thu,
    Fri,
    Sat,
    Sun
};

// Every day from 2000-01-01 to 2099-12-31: number -> date -> number, one weekday step a day
static bool whole_range_is_consistent(void) {
    CalDate previous = date(2000, 1, 1);
    for(int32_t n = 0; n <= 36524; n++) {
        CalDate d = cal_from_days(n);
        if(!cal_valid(d) || cal_to_days(d) != n) return false;
        if(cal_weekday(d) != (uint8_t)((n + Sat) % 7)) return false;
        if(n > 0 && cal_compare(previous, d) >= 0) return false;
        previous = d;
    }
    return true;
}

static bool table_is_well_formed(void) {
    const CalNationalDay* before = NULL;
    for(size_t i = 0; i < cal_national_count(); i++) {
        const CalNationalDay* day = cal_national_at(i);
        if(!day || !day->name || strlen(day->name) == 0) return false;
        if(strlen(day->name) > CAL_NAME_MAX) return false;
        if(day->countries == 0 || (day->countries & ~(CAL_AL | CAL_KS)) != 0) return false;
        // a real date in a year that is not a leap year, so never 29 February
        if(!cal_valid(date(2026, day->month, day->day))) return false;
        if(before && (before->month > day->month ||
                      (before->month == day->month && before->day >= day->day))) {
            return false; // must be in date order, one row a date
        }
        before = day;
    }
    return cal_national_at(cal_national_count()) == NULL;
}

static bool is_day(const CalNationalDay* day, uint8_t countries, const char* name) {
    return day && day->countries == countries && strcmp(day->name, name) == 0;
}

int main(void) {
    CalDate when;

    // weekdays
    check(cal_weekday(date(2026, 12, 14)) == Mon, "2026-12-14 is a Monday");
    check(cal_weekday(date(2000, 1, 1)) == Sat, "2000-01-01 is a Saturday");
    check(cal_weekday(date(2099, 12, 31)) == Thu, "2099-12-31 is a Thursday");
    check(cal_weekday(date(2024, 2, 29)) == Thu, "2024-02-29 is a Thursday");
    check(cal_weekday(date(2008, 2, 17)) == Sun, "2008-02-17 is a Sunday");
    check(cal_weekday(date(2012, 11, 28)) == Wed, "2012-11-28 is a Wednesday");
    check(cal_weekday(date(2020, 2, 29)) == Sat, "2020-02-29 is a Saturday");

    // leap years and month lengths
    check(cal_is_leap(2024), "2024 is a leap year");
    check(cal_is_leap(2000), "2000 is a leap year");
    check(!cal_is_leap(2026), "2026 is not a leap year");
    check(!cal_is_leap(2099) && !cal_is_leap(2100), "2099 and 2100 are not leap years");
    check(cal_days_in_month(2024, 2) == 29, "February 2024 has 29 days");
    check(cal_days_in_month(2026, 2) == 28, "February 2026 has 28 days");
    check(
        cal_days_in_month(2026, 4) == 30 && cal_days_in_month(2026, 12) == 31,
        "April has 30 days, December has 31");
    check(
        cal_days_in_month(2026, 0) == 0 && cal_days_in_month(2026, 13) == 0,
        "months 0 and 13 have no days");

    // days between dates
    check(
        cal_days_between(date(2026, 12, 14), date(2027, 2, 17)) == 65,
        "2026-12-14 to 2027-02-17 is 65 days");
    check(
        cal_days_between(date(2027, 2, 17), date(2026, 12, 14)) == -65,
        "2027-02-17 back to 2026-12-14 is -65 days");
    check(
        cal_days_between(date(2026, 12, 14), date(2026, 12, 25)) == 11,
        "2026-12-14 to 2026-12-25 is 11 days");
    check(
        cal_days_between(date(2024, 1, 1), date(2025, 1, 1)) == 366,
        "2024-01-01 to 2025-01-01 is 366 days");
    check(
        cal_days_between(date(2000, 1, 1), date(2099, 12, 31)) == 36524,
        "2000-01-01 to 2099-12-31 is 36524 days");

    // adding days
    check(
        same(cal_add_days(date(2026, 12, 31), 1), 2027, 1, 1), "2026-12-31 + 1 day = 2027-01-01");
    check(
        same(cal_add_days(date(2024, 2, 28), 1), 2024, 2, 29), "2024-02-28 + 1 day = 2024-02-29");
    check(
        same(cal_add_days(date(2026, 3, 1), -1), 2026, 2, 28), "2026-03-01 - 1 day = 2026-02-28");
    check(
        same(cal_add_days(date(2026, 12, 14), 7), 2026, 12, 21),
        "2026-12-14 + 7 days = 2026-12-21");
    check(
        same(cal_add_days(date(2026, 12, 14), 65), 2027, 2, 17),
        "2026-12-14 + 65 days = 2027-02-17");
    check(
        same(cal_add_days(date(2099, 12, 31), 1), 2099, 12, 31) &&
            same(cal_add_days(date(2000, 1, 1), -1), 2000, 1, 1),
        "adding days stops at 2000-01-01 and 2099-12-31");

    // adding months
    check(
        same(cal_add_months(date(2026, 1, 31), 1), 2026, 2, 28),
        "2026-01-31 + 1 month = 2026-02-28");
    check(
        same(cal_add_months(date(2024, 1, 31), 1), 2024, 2, 29),
        "2024-01-31 + 1 month = 2024-02-29");
    check(
        same(cal_add_months(date(2026, 12, 14), 1), 2027, 1, 14),
        "2026-12-14 + 1 month = 2027-01-14");
    check(
        same(cal_add_months(date(2026, 1, 14), -1), 2025, 12, 14),
        "2026-01-14 - 1 month = 2025-12-14");
    check(
        same(cal_add_months(date(2099, 12, 14), 1), 2099, 12, 14) &&
            same(cal_add_months(date(2000, 1, 14), -1), 2000, 1, 14),
        "adding months stops at January 2000 and December 2099");

    // the month grid, weeks from Monday
    check(
        cal_first_column(2026, 12) == Tue && cal_week_rows(2026, 12) == 5,
        "December 2026 starts on a Tuesday and needs 5 rows");
    check(
        cal_first_column(2026, 8) == Sat && cal_week_rows(2026, 8) == 6,
        "August 2026 starts on a Saturday and needs 6 rows");
    check(
        cal_first_column(2026, 11) == Sun && cal_week_rows(2026, 11) == 6,
        "November 2026 starts on a Sunday and needs 6 rows");
    check(
        cal_first_column(2027, 2) == Mon && cal_week_rows(2027, 2) == 4,
        "February 2027 starts on a Monday and needs 4 rows");
    check(
        cal_first_column(2026, 2) == Sun && cal_week_rows(2026, 2) == 5,
        "February 2026 starts on a Sunday and needs 5 rows");
    check(
        cal_first_column(2000, 1) == Sat && cal_week_rows(2000, 1) == 6,
        "January 2000 starts on a Saturday and needs 6 rows");

    // bad input
    check(
        !cal_valid(date(2026, 2, 29)) && !cal_valid(date(1999, 12, 31)) &&
            !cal_valid(date(2100, 1, 1)) && cal_valid(date(2024, 2, 29)),
        "2026-02-29, 1999 and 2100 are refused; 2024-02-29 is accepted");
    check(
        same(cal_clamp(0, 0, 0), 2000, 1, 1) && same(cal_clamp(2026, 2, 31), 2026, 2, 28) &&
            same(cal_clamp(2150, 14, 40), 2099, 12, 31),
        "a clock that was never set is pulled into range");
    check(whole_range_is_consistent(), "all 36525 days convert both ways with the right weekday");

    // names
    check(
        strcmp(cal_month_short(12), "Dec") == 0 && strcmp(cal_month_short(13), "") == 0 &&
            strcmp(cal_weekday_short(Mon), "Mon") == 0 && strcmp(cal_weekday_short(7), "") == 0,
        "month and weekday names, with nothing for a bad number");

    // national days
    check(
        table_is_well_formed(), "national days: date order, real dates, names of 1-30 characters");
    check(
        is_day(cal_national_find(11, 28), CAL_AL, "Independence Day"),
        "28 November is Independence Day, Albania (as in Home)");
    check(
        is_day(cal_national_find(11, 29), CAL_AL, "Liberation Day"),
        "29 November is Liberation Day, Albania (as in Home)");
    check(
        is_day(cal_national_find(2, 17), CAL_KS, "Independence Day"),
        "17 February is Independence Day, Kosova (as in Home)");
    check(
        is_day(cal_national_find(12, 25), CAL_AL | CAL_KS, "Christmas Day"),
        "25 December is Christmas Day in both countries");
    check(
        cal_national_find(12, 14) == NULL && cal_national_find(2, 29) == NULL,
        "14 December and 29 February are not national days");
    check(
        cal_national_upcoming_count(date(2026, 12, 14)) == cal_national_count(),
        "every national day comes once in the 12 months from 2026-12-14");
    check(
        is_day(
            cal_national_upcoming(date(2026, 12, 14), 0, &when),
            CAL_AL | CAL_KS,
            "Christmas Day") &&
            same(when, 2026, 12, 25),
        "from 2026-12-14 the nearest is Christmas Day on 2026-12-25");
    check(
        is_day(cal_national_upcoming(date(2026, 12, 14), 3, &when), CAL_KS, "Independence Day") &&
            same(when, 2027, 2, 17),
        "from 2026-12-14 the fourth is Independence Day, Kosova on 2027-02-17");
    check(
        is_day(
            cal_national_upcoming(date(2026, 12, 14), cal_national_count() - 1, &when),
            CAL_AL,
            "National Youth Day") &&
            same(when, 2027, 12, 8),
        "from 2026-12-14 the last is National Youth Day on 2027-12-08");
    check(
        cal_national_upcoming(date(2026, 12, 14), cal_national_count(), &when) == NULL,
        "there is nothing after the last one");
    check(
        is_day(
            cal_national_upcoming(date(2026, 12, 25), 0, &when),
            CAL_AL | CAL_KS,
            "Christmas Day") &&
            same(when, 2026, 12, 25),
        "on 2026-12-25 the nearest is that same day");
    check(
        cal_national_upcoming_count(date(2099, 12, 1)) == 2 &&
            cal_national_upcoming_count(date(2099, 12, 26)) == 0 &&
            cal_national_upcoming(date(2099, 12, 26), 0, &when) == NULL,
        "nothing is listed past 2099");

    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}

#endif // SHQIPE_CALENDAR_HOST_TEST
