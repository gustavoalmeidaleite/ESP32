#pragma once

#include <Arduino.h>
#include <math.h>
#include <time.h>

namespace dashboard::domain::moon {

inline void calcMoonPhaseNow(time_t nowLocal, char outPhase[16], int &outIllumPct) {
  // Aproximação astronômica suficiente para UI embarcada.
  const double synodic = 29.53058867;
  double jd = 2440587.5 + ((double)nowLocal / 86400.0);
  double days = jd - 2451550.1;
  double age = fmod(days, synodic);
  if (age < 0) age += synodic;
  double illum = 0.5 * (1.0 - cos((2.0 * PI * age) / synodic));
  outIllumPct = (int)round(illum * 100.0);

  if (age < 1.84566) {
    strcpy(outPhase, "Lua nova");
  } else if (age < 5.53699) {
    strcpy(outPhase, "Crescente");
  } else if (age < 9.22831) {
    strcpy(outPhase, "Quarto cres.");
  } else if (age < 12.91963) {
    strcpy(outPhase, "Gibosa cres.");
  } else if (age < 16.61096) {
    strcpy(outPhase, "Lua cheia");
  } else if (age < 20.30228) {
    strcpy(outPhase, "Gibosa mingu.");
  } else if (age < 23.99361) {
    strcpy(outPhase, "Quarto mingu.");
  } else if (age < 27.68493) {
    strcpy(outPhase, "Minguante");
  } else {
    strcpy(outPhase, "Lua nova");
  }
}

inline float calcMoonAgeDays(time_t nowLocal) {
  const double synodic = 29.53058867;
  double jd = 2440587.5 + ((double)nowLocal / 86400.0);
  double days = jd - 2451550.1;
  double age = fmod(days, synodic);
  if (age < 0) age += synodic;
  return (float)age;
}

}  // namespace dashboard::domain::moon

