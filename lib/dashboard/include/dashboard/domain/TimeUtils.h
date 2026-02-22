#pragma once

#include <Arduino.h>
#include <time.h>

namespace dashboard::domain::timeutils {

inline const char *weekdayPt(int wday) {
  static const char *names[] = {"Dom", "Seg", "Ter", "Qua", "Qui", "Sex", "Sab"};
  if (wday < 0 || wday > 6) return "---";
  return names[wday];
}

inline bool isClockValid() {
  // Evita cálculo astronômico com epoch inválido.
  return time(nullptr) > 1704067200;  // 2024-01-01 UTC
}

inline void trimHour(const char *isoDateTime, char out[6]) {
  // "2026-02-20T14:00" -> "14:00"
  if (!isoDateTime || strlen(isoDateTime) < 16) {
    strcpy(out, "--:--");
    return;
  }
  out[0] = isoDateTime[11];
  out[1] = isoDateTime[12];
  out[2] = ':';
  out[3] = isoDateTime[14];
  out[4] = isoDateTime[15];
  out[5] = '\0';
}

inline void isoToHHMM(const String &iso, char out[6]) {
  if (iso.length() < 16) {
    strcpy(out, "--:--");
    return;
  }
  out[0] = iso[11];
  out[1] = iso[12];
  out[2] = ':';
  out[3] = iso[14];
  out[4] = iso[15];
  out[5] = '\0';
}

inline void parseAmPmTo24(const char *in, char out[6]) {
  // Ex.: "6:05 AM" -> "06:05"
  if (!in || strlen(in) < 4) {
    strcpy(out, "--:--");
    return;
  }
  int h = 0, m = 0;
  char ap[3] = {0};
  if (sscanf(in, "%d:%d %2s", &h, &m, ap) != 3) {
    strcpy(out, "--:--");
    return;
  }
  bool pm = (ap[0] == 'P' || ap[0] == 'p');
  if (pm && h < 12) h += 12;
  if (!pm && h == 12) h = 0;
  snprintf(out, 6, "%02d:%02d", h, m);
}

inline void formatDayLength(uint32_t sec, char out[9]) {
  uint32_t h = sec / 3600UL;
  uint32_t m = (sec % 3600UL) / 60UL;
  uint32_t s = sec % 60UL;
  snprintf(out, 9, "%02lu:%02lu:%02lu", (unsigned long)h, (unsigned long)m, (unsigned long)s);
}

}  // namespace dashboard::domain::timeutils

