/* rgnmea.h - the car's fix as CARPLAY's own composer reads it, and our two NMEA sentences of it (the hook of CARPLAY, Entry Evo).
   Included by rgcinemo.c; plain C with nothing of the hook in it, so that it builds on the host for its test
   (analysis_car_20261220/scripts/test_nmea.c). */
#ifndef RGNMEA_H
#define RGNMEA_H

/* The fix as CARPLAY's own composer reads it (LocationInformationTrigger, Ghidra 0x1d281c; the record its callbacks fill,
   Ghidra 0x4b74c0 = static 0x4a74c0, found by gps_record() in rgcinemo.c). The callbacks come from libgnsssv's handle thread
   (fw_20240219/ghidra/fn_handle_new.c, its message 0x11), one TGNSSPosition and one TGNSSCourse per message:
     cbPosition  +0x60 the time stamp (the library's own, taken when it got the message), +0x68 latitude, +0x70 longitude (degrees),
                 +0x78 the altitude (a FLOAT, metres), +0x7c the validity bits (1 latitude, 2 longitude, 4 altitude: 3 or 7 for a
                 2D / 3D fix, 0 for any other - the callback runs all the same)
     cbCourse    +0x48 the time stamp, +0x50 the speed (m/s), +0x54 a course the library leaves at 0, +0x58 the heading (degrees),
                 +0x5c the validity bits (1 speed, 4 heading: 5 for a 2D / 3D fix, else 0)
     cbUTCDate   +0x30 day, +0x31 month, +0x32 year, +0x38 hour, +0x39 minute, +0x3a second
   The stock composer prints the altitude from +0x78 and, for RMC, the speed (+0x50 x 1.948 = knots) and the heading (+0x58)
   while their bits are set, keeping the last valid pair otherwise; its RMC says V when the position, the speed or the heading is
   not valid. The kit of 2026-12-23 (gps6) took the altitude for a double and the speed, the course and their bits from
   +0x158 / +0x160 / +0x164 - copies that cbCourseSend makes elsewhere, and they stayed at 0: every RMC of that kit said 0.000
   knots and 0.0000 degrees (the car of 2026-12-24: Apple Maps looking north all the way, the speed behind). */
typedef struct {
  double lat, lon; /* degrees, north and east positive */
  float alt;       /* metres */
  float speed;     /* m/s */
  float head;      /* degrees */
  u32 pbits, cbits;
  u32 ts;          /* the position's time stamp, low word: a new value = a new fix */
  unsigned hh, mm, ss, day, mon, year;
} gps_fix;

extern void *dlopen(const char *, int);
extern void *dlsym(void *, const char *);

static double gps_abs(double v) { return v < 0 ? -v : v; }

static void gps_read(const volatile unsigned char *rec, gps_fix *f) {
  f->lat = *(const volatile double *)(rec + 0x68), f->lon = *(const volatile double *)(rec + 0x70);
  f->alt = *(const volatile float *)(rec + 0x78);
  f->pbits = *(const volatile u32 *)(rec + 0x7c);
  f->speed = *(const volatile float *)(rec + 0x50);
  f->head = *(const volatile float *)(rec + 0x58);
  f->cbits = *(const volatile u32 *)(rec + 0x5c);
  f->ts = *(const volatile u32 *)(rec + 0x60);
  f->hh = rec[0x38], f->mm = rec[0x39], f->ss = rec[0x3a];
  f->day = rec[0x30], f->mon = rec[0x31];
  f->year = rec[0x32] | (unsigned)rec[0x33] << 8;
}

/* the position can go out: flagged valid by the library (a 2D / 3D fix), inside the limits, not NaN, and not the 0, 0 of an
   empty record (sent, it would put the car off Africa) */
static int gps_pos_valid(const gps_fix *f) {
  return (f->pbits & 3) == 3 && f->lat == f->lat && f->lon == f->lon && !(gps_abs(f->lat) > 90) && !(gps_abs(f->lon) > 180) &&
         !(f->lat == 0 && f->lon == 0);
}
/* the speed in knots (1 m/s = 1.9438445 knots) and the heading in degrees, each where the library flags it valid and inside the
   limits the stock composer tests (999.9 knots, 359.9 degrees); the bits of the answer say which are (1 speed, 2 heading) */
static int gps_motion(const gps_fix *f, float *knots, float *deg) {
  int ok = 0;
  *knots = 0.0f, *deg = 0.0f;
  if ((f->cbits & 1) && f->speed == f->speed) {
    float k = f->speed * 1.9438445f;
    if (k >= 0 && k <= 999.9f)
      *knots = k, ok |= 1;
  }
  if ((f->cbits & 4) && f->head == f->head && f->head >= 0 && f->head <= 359.9f)
    *deg = f->head, ok |= 2;
  return ok;
}

/* the NMEA checksum as CARPLAY's own composer appends it (0x3f946c "$%s*%02X"): the XOR of the characters between the $ and the * */
static void gps_checksum(char *s, size_t n) {
  unsigned char x = 0;
  size_t k;
  for (k = 1; k + 4 < n && s[k] && s[k] != '*'; k++)
    x ^= (unsigned char)s[k];
  if (k + 4 <= n)
    snprintf(s + k, n - k, "*%02X", x);
}

/* ddmm.mmmmmm (dddmm for a longitude): rounded at the sixth decimal, never 60 minutes */
static void gps_coord(double a, int wide, char *o, size_t n) {
  long mi = (long)((a - (double)(int)a) * 60000000.0 + 0.5);
  int d = (int)a;
  if (mi >= 60000000)
    d++, mi -= 60000000;
  snprintf(o, n, wide ? "%03d%02ld.%06ld" : "%02d%02ld.%06ld", d, mi / 1000000, mi % 1000000);
}

static long gps_days(long y, long m, long d) { /* days since 1970-01-01 (H. Hinnant's algorithm) */
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}
static void gps_civil(long z, long *y, long *m, long *d) {
  z += 719468;
  long era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097;
  long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, y0 = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  long mp = (5 * doy + 2) / 153;
  *y = y0 + (mp >= 10), *m = mp + (mp < 10 ? 3 : -9), *d = doy - (153 * mp + 2) / 5 + 1;
}

/* the position taken forward by metres along a heading (the test lead): sin and cos from the unit's libm, looked up once;
   without the library the fix is left as it is */
static double (*gps_sin)(double), (*gps_cos)(double);
static void gps_lead(gps_fix *f, double metres, double deg) {
  if (!gps_sin) {
    void *m = dlopen("libm.so.6", 2);
    if (m)
      gps_sin = (double (*)(double))dlsym(m, "sin"), gps_cos = (double (*)(double))dlsym(m, "cos");
  }
  if (!gps_sin || !gps_cos)
    return;
  double r = deg * 0.017453292519943295;
  f->lat += metres * gps_cos(r) / 111320.0;
  f->lon += metres * gps_sin(r) / (111320.0 * gps_cos(f->lat * 0.017453292519943295));
}

/* $GPRMC and $GPGGA of a valid fix, in the layout of CARPLAY's own composer (the car of 2026-12-23: its GGA is
   "$GPGGA,095558.00,5956.357434,N,03014.324376,E,1,,,0.0,M,,M,,*54"; its RMC is
   "%05s,%02d%02d%02d.00,%c,%011.6f,%c,%012.6f,%c,%.3f,%.4f,%02d%02d%s,,," with a four-digit year; here ddmmyy as NMEA has it),
   each with its checksum. RMC: status A; speed and course where the library flags them valid, both fields EMPTY where it does
   not (the stock composer prints its last valid pair and says V, a sentence the phone may drop whole; the kit of 2026-12-23
   printed 0.000 and 0.0000: standing still, heading north). GGA: quality 1, satellites and HDOP empty as the stock has them,
   the altitude. Without a usable time in the fix, the unit's clock (now).
   The two test switches, not in the menu: off_m moves the latitude north (metres); lead_tenths takes the position forward
   along its heading by speed x lead - cbPosition has CARPLAY's timer send 500 ms after every fix - and stamps it that much
   later (hundredths in the time field). */
static void gps_compose(const gps_fix *in, int off_m, int lead_tenths, long now, char *rmc, size_t nrmc, char *gga, size_t ngga) {
  char la[24], lo[24], date[12], sp[12] = "", co[12] = "";
  gps_fix f = *in;
  float knots, deg;
  unsigned hun = 0;
  int motion = gps_motion(&f, &knots, &deg);
  long days, secs, y, mo, dd;
  f.lat += (double)off_m / 111320.0;
  if (lead_tenths > 0 && motion == 3) {
    hun = (unsigned)lead_tenths * 10;
    gps_lead(&f, (double)f.speed * lead_tenths / 10.0, deg);
  }
  if (f.hh < 24 && f.mm < 60 && f.ss < 60 && f.day >= 1 && f.day <= 31 && f.mon >= 1 && f.mon <= 12 && f.year >= 2000 && f.year <= 2099)
    days = gps_days(f.year, f.mon, f.day), secs = f.hh * 3600 + f.mm * 60 + f.ss;
  else { /* the fix carries no time (not yet, or the unit's clock) */
    days = now / 86400 - (now < 0 && now % 86400 ? 1 : 0), secs = now - days * 86400;
  }
  secs += hun / 100, hun %= 100;
  days += secs / 86400, secs %= 86400;
  gps_civil(days, &y, &mo, &dd);
  f.mon = (unsigned)mo, f.day = (unsigned)dd, f.year = (unsigned)(y % 100);
  f.hh = (unsigned)(secs / 3600), f.mm = (unsigned)(secs / 60 % 60), f.ss = (unsigned)(secs % 60);
  gps_coord(f.lat < 0 ? -f.lat : f.lat, 0, la, sizeof la);
  gps_coord(f.lon < 0 ? -f.lon : f.lon, 1, lo, sizeof lo);
  snprintf(date, sizeof date, "%02u%02u%02u", f.day, f.mon, f.year);
  if (motion & 1)
    snprintf(sp, sizeof sp, "%.3f", (double)knots);
  if (motion & 2)
    snprintf(co, sizeof co, "%.4f", (double)deg);
  snprintf(rmc, nrmc, "$GPRMC,%02u%02u%02u.%02u,A,%s,%c,%s,%c,%s,%s,%s,,,", f.hh, f.mm, f.ss, hun, la, f.lat < 0 ? 'S' : 'N', lo,
           f.lon < 0 ? 'W' : 'E', sp, co, date);
  gps_checksum(rmc, nrmc);
  snprintf(gga, ngga, "$GPGGA,%02u%02u%02u.%02u,%s,%c,%s,%c,1,,,%.1f,M,,M,,", f.hh, f.mm, f.ss, hun, la, f.lat < 0 ? 'S' : 'N', lo,
           f.lon < 0 ? 'W' : 'E', (double)f.alt);
  gps_checksum(gga, ngga);
}

/* the newest of the wheel speeds CARPLAY's PASCD sentence carries: navTimPascd puts the car's speed signal (m/s) into a ring
   of twenty every 100 ms, at +0x1ac, the index at +0x1a4 pointing past the newest one (0 before the first) */
static float gps_wheel(const volatile unsigned char *rec) {
  unsigned idx = rec[0x1a4] | (unsigned)rec[0x1a5] << 8;
  if (!idx || idx > 20)
    return 0.0f;
  return *(const volatile float *)(rec + 0x1ac + (idx + 19) % 20 * 8);
}

#endif
