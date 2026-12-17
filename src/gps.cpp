#include "gps.h"
#include "config.h"
#include "rtcclock.h"
#include <HardwareSerial.h>

namespace gps {

static HardwareSerial Ser(1);     // the single UART1 owner
static bool   s_begun = false;
static bool   s_fix   = false;
static double s_lat = 0, s_lon = 0;
static int    s_sats = 0;
static String s_nmea;

void begin() {
  if (s_begun) return;
  Ser.begin(9600, SERIAL_8N1, LORA_GPS_RX, LORA_GPS_TX);
  s_begun = true;
}

// Parse a $--GGA sentence: fix quality, sats, and ddmm.mmmm lat/lon.
static bool parseGGA(const String& s) {
  if (!s.startsWith("$GPGGA") && !s.startsWith("$GNGGA")) return false;
  int f = 0; String tok;
  double rlat = 0, rlon = 0; char ns = 0, ew = 0; int quality = 0, sats = 0;
  for (int i = 0; i <= (int)s.length(); ++i) {
    char c = (i < (int)s.length()) ? s[i] : ',';
    if (c == ',' || c == '*') {
      switch (f) {
        case 2: rlat = tok.toDouble(); break;
        case 3: ns = tok.length() ? tok[0] : 0; break;
        case 4: rlon = tok.toDouble(); break;
        case 5: ew = tok.length() ? tok[0] : 0; break;
        case 6: quality = tok.toInt(); break;
        case 7: sats = tok.toInt(); break;
      }
      f++; tok = "";
    } else tok += c;
  }
  if (quality == 0 || rlat == 0 || rlon == 0) { s_fix = false; return false; }
  double latd = (int)(rlat / 100); s_lat = latd + (rlat - latd * 100) / 60.0;
  double lond = (int)(rlon / 100); s_lon = lond + (rlon - lond * 100) / 60.0;
  if (ns == 'S') s_lat = -s_lat;
  if (ew == 'W') s_lon = -s_lon;
  s_sats = sats; s_fix = true;
  return true;
}

// $--RMC,hhmmss,A,lat,N,lon,E,spd,cog,ddmmyy,...  -> seed the software clock.
static void parseRMC(const String& s) {
  if (!s.startsWith("$GPRMC") && !s.startsWith("$GNRMC")) return;
  int f = 0; String tok, tm, dt; char status = 0;
  for (int i = 0; i <= (int)s.length(); ++i) {
    char c = (i < (int)s.length()) ? s[i] : ',';
    if (c == ',' || c == '*') {
      if (f == 1) tm = tok;
      else if (f == 2) status = tok.length() ? tok[0] : 0;
      else if (f == 9) dt = tok;
      f++; tok = "";
    } else tok += c;
  }
  if (status != 'A' || tm.length() < 6 || dt.length() < 6) return;
  int hh = tm.substring(0, 2).toInt(), mi = tm.substring(2, 4).toInt(), ss = tm.substring(4, 6).toInt();
  int dd = dt.substring(0, 2).toInt(), mo = dt.substring(2, 4).toInt(), yy = dt.substring(4, 6).toInt();
  clk::setUTC(2000 + yy, mo, dd, hh, mi, ss);
}

void update() {
  if (!s_begun) return;
  while (Ser.available()) {
    char c = Ser.read();
    if (c == '\n') { parseGGA(s_nmea); parseRMC(s_nmea); s_nmea = ""; }
    else if (c != '\r') s_nmea += c;
    if (s_nmea.length() > 120) s_nmea = "";
  }
}

bool   hasFix() { return s_fix; }
double lat()    { return s_lat; }
double lon()    { return s_lon; }
int    sats()   { return s_sats; }
String csv()    { return s_fix ? (String(s_lat, 6) + "," + String(s_lon, 6)) : String(","); }

}  // namespace gps
