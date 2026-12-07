#include "lunar.h"
#include <math.h>

static int jd_from_date(int dd, int mm, int yy) {
    int a = (14 - mm) / 12, y = yy + 4800 - a, m = mm + 12 * a - 3;
    int jd = dd + (153 * m + 2) / 5 + 365 * y + y / 4 - y / 100 + y / 400 - 32045;
    if (jd < 2299161) jd = dd + (153 * m + 2) / 5 + 365 * y + y / 4 - 32083;
    return jd;
}
static double new_moon(int k) {
    double T = k / 1236.85, T2 = T * T, T3 = T2 * T, dr = M_PI / 180;
    double Jd1 = 2415020.75933 + 29.53058868 * k + 0.0001178 * T2 - 0.000000155 * T3;
    Jd1 += 0.00033 * sin((166.56 + 132.87 * T - 0.009173 * T2) * dr);
    double M = 359.2242 + 29.10535608 * k - 0.0000333 * T2 - 0.00000347 * T3;
    double Mpr = 306.0253 + 385.81691806 * k + 0.0107306 * T2 + 0.00001236 * T3;
    double F = 21.2964 + 390.67050646 * k - 0.0016528 * T2 - 0.00000239 * T3;
    double C1 = (0.1734 - 0.000393 * T) * sin(M * dr) + 0.0021 * sin(2 * dr * M);
    C1 -= 0.4068 * sin(Mpr * dr) + 0.0161 * sin(dr * 2 * Mpr);
    C1 -= 0.0004 * sin(dr * 3 * Mpr);
    C1 += 0.0104 * sin(dr * 2 * F) - 0.0051 * sin(dr * (M + Mpr));
    C1 -= 0.0074 * sin(dr * (M - Mpr)) + 0.0004 * sin(dr * (2 * F + M));
    C1 -= 0.0004 * sin(dr * (2 * F - M)) - 0.0006 * sin(dr * (2 * F + Mpr));
    C1 += 0.0010 * sin(dr * (2 * F - Mpr)) + 0.0005 * sin(dr * (2 * Mpr + M));
    double dt = (T < -11) ? 0.001 + 0.000839 * T + 0.0002261 * T2 - 0.00000845 * T3 - 0.000000081 * T * T3
                          : -0.000278 + 0.000265 * T + 0.000262 * T2;
    return Jd1 + C1 - dt;
}
static int new_moon_day(int k, double tz) { return (int)(new_moon(k) + 0.5 + tz / 24); }
static int sun_longitude(int jdn, double tz) {
    double T = (jdn - 2451545.5 - tz / 24) / 36525, T2 = T * T, dr = M_PI / 180;
    double M = 357.52910 + 35999.05030 * T - 0.0001559 * T2 - 0.00000048 * T * T2;
    double L0 = 280.46645 + 36000.76983 * T + 0.0003032 * T2;
    double DL = (1.914600 - 0.004817 * T - 0.000014 * T2) * sin(dr * M);
    DL += (0.019993 - 0.000101 * T) * sin(dr * 2 * M) + 0.000290 * sin(dr * 3 * M);
    double L = (L0 + DL) * dr;
    L -= M_PI * 2 * (int)(L / (M_PI * 2));
    return (int)(L / M_PI * 6);
}
static int lunar_month11(int yy, double tz) {
    int off = jd_from_date(31, 12, yy) - 2415021;
    int k = (int)(off / 29.530588853);
    int nm = new_moon_day(k, tz);
    if (sun_longitude(nm, tz) >= 9) nm = new_moon_day(k - 1, tz);
    return nm;
}
static int leap_month_offset(int a11, double tz) {
    int k = (int)((a11 - 2415021.076998695) / 29.530588853 + 0.5);
    int last, i = 1, arc = sun_longitude(new_moon_day(k + i, tz), tz);
    do { last = arc; i++; arc = sun_longitude(new_moon_day(k + i, tz), tz); } while (arc != last && i < 14);
    return i - 1;
}
void lunar_convert(int dd, int mm, int yy, int* ld, int* lm, int* ly) {
    const double tz = 7.0;
    int dayNumber = jd_from_date(dd, mm, yy);
    int k = (int)((dayNumber - 2415021.076998695) / 29.530588853);
    int monthStart = new_moon_day(k + 1, tz);
    if (monthStart > dayNumber) monthStart = new_moon_day(k, tz);
    int a11 = lunar_month11(yy, tz), b11 = a11;
    if (a11 >= monthStart) a11 = lunar_month11(yy - 1, tz);
    else b11 = lunar_month11(yy + 1, tz);
    *ld = dayNumber - monthStart + 1;
    int diff = (monthStart - a11) / 29;
    int m = diff + 11;
    if (b11 - a11 > 365) {
        int leap = leap_month_offset(a11, tz);
        if (diff >= leap) m = diff + 10;
    }
    if (m > 12) m -= 12;
    *lm = m;
    *ly = (m >= 11 && mm <= 2) ? yy - 1 : yy;
}

