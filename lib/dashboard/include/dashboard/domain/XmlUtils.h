#pragma once

#include <Arduino.h>
#include <time.h>

namespace dashboard::domain::xmlutils {

inline float parseXmlFloat(String s) {
  s.trim();
  if (s.length() == 0) return NAN;
  s.replace(",", ".");
  return s.toFloat();
}

inline String extractXmlTagValue(const String &src, const char *tag, int from = 0) {
  String openTag = "<" + String(tag) + ">";
  String closeTag = "</" + String(tag) + ">";
  int p1 = src.indexOf(openTag, from);
  if (p1 < 0) return "";
  p1 += openTag.length();
  int p2 = src.indexOf(closeTag, p1);
  if (p2 < 0) return "";
  return src.substring(p1, p2);
}

inline time_t parseDataHoraAna(const String &dt) {
  // formato esperado: YYYY-MM-DD HH:MM:SS
  if (dt.length() < 19) return 0;
  struct tm t = {};
  t.tm_year = dt.substring(0, 4).toInt() - 1900;
  t.tm_mon = dt.substring(5, 7).toInt() - 1;
  t.tm_mday = dt.substring(8, 10).toInt();
  t.tm_hour = dt.substring(11, 13).toInt();
  t.tm_min = dt.substring(14, 16).toInt();
  t.tm_sec = dt.substring(17, 19).toInt();
  t.tm_isdst = -1;
  return mktime(&t);
}

}  // namespace dashboard::domain::xmlutils

