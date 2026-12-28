// DE: Verhalten: umherschauen, Gesicht ansehen, wieder loslassen.
//     Winkel in Grad: Schwenken positiv = nach links (aus Sicht des Roboters), Neigen positiv = nach oben.
// EN: Behavior: look around, look at a face, let go again.
//     Angles in degrees: pan positive = left (seen from the robot), tilt positive = up.
#pragma once
#include <math.h>
#include <stdint.h>
#include "gesicht.h"

enum Zustand { UMSCHAUEN, ANSEHEN, HALTEN };

struct Verhalten {
  // Einstellungen / settings
  float naeheCm = 110;          // Blickkontakt ab / eye contact from
  bool umher = true;            // umherschauen / look around
  float panMin = -80, panMax = 80, tiltMin = -40, tiltMax = 55;

  // Ergebnis / result
  Zustand zustand = UMSCHAUEN;
  float zielPan = 0, zielTilt = 0;
  float abstandCm = 0;          // vom angesehenen Gesicht
  int aktiv = -1;               // Nummer des angesehenen Gesichts in der letzten Liste

  static constexpr float BRENNWEITE = 153.7f;      // Bildpunkte bei 160 Punkten Breite, OV2640 mit etwa 55 Grad
  static constexpr float GESICHT_CM = 19.0f;       // so breit ist der Rahmen des Gesichtsfinders
  static constexpr uint32_t GEDULD_MS = 900;       // so lange wartet er, wenn der Blick abreisst
  static float cm(float groesse) { return BRENNWEITE * GESICHT_CM / groesse; }

  // Wo stuende das angesehene Gesicht im Bild, wenn die Kamera nach (pan, tilt) schaut?
  bool erwartet(float pan, float tilt, int b, int h, Fund &f) const {
    if (zustand == UMSCHAUEN) return false;
    f.x = b / 2.0f - BRENNWEITE * tanf(bogen(gPan - pan) * cosf(bogen(tilt)));
    f.y = h / 2.0f - BRENNWEITE * tanf(bogen(gTilt - tilt));
    f.groesse = groesse;
    return f.x > 0 && f.x < b && f.y > 0 && f.y < h;
  }

  // Einmal pro Kamerabild / once per image. pan und tilt: Blickrichtung, als das Bild entstand
  void bild(uint32_t jetzt, const Fund *f, int n, int b, int h, float pan, float tilt, float zufall1, float zufall2) {
    aktiv = -1;
    if (zustand == UMSCHAUEN) {
      // Das groesste Gesicht ist das naechste / the largest face is the closest
      if (n > 0 && cm(f[0].groesse) <= naeheCm) {
        if (++gesehen >= 2) {
          zustand = ANSEHEN;
          spitze = f[0].sicher;
          staerke = f[0].sicher;
          uebernehmen(f[0], b, h, pan, tilt, 1.0f);
          aktiv = 0;
          letzterBlick = jetzt;
          return;
        }
      } else {
        gesehen = 0;
      }
      if (gesehen == 0) umherschauen(jetzt, zufall1, zufall2);
      return;
    }

    // Dasselbe Gesicht wiederfinden / find the same face again
    int bestes = -1;
    float weite = 14;
    for (int i = 0; i < n; i++) {
      float p, t;
      richtung(f[i], b, h, pan, tilt, p, t);
      const float d = hypotf(p - gPan, t - gTilt);
      if (d < weite && f[i].groesse > groesse * 0.6f && f[i].groesse < groesse * 1.7f) { weite = d; bestes = i; }
    }
    if (bestes >= 0) {
      const Fund &g = f[bestes];
      staerke += 0.4f * (g.sicher - staerke);
      spitze *= 0.995f;
      if (staerke > spitze) spitze = staerke;
      uebernehmen(g, b, h, pan, tilt, 0.6f);
      // Dreht sich der Kopf weg, wird der Treffer schwaecher / turning away weakens the match
      const bool schautHer = staerke > spitze * 0.3f;
      if (schautHer && cm(groesse) <= naeheCm * 1.25f) {
        zustand = ANSEHEN;
        aktiv = bestes;
        letzterBlick = jetzt;
        return;
      }
    }
    zustand = HALTEN;
    if (jetzt - letzterBlick > GEDULD_MS) {
      zustand = UMSCHAUEN;
      gesehen = 0;
      abstandCm = 0;
      naechsterBlick = jetzt + 600;
    }
  }

  void pause() { zustand = UMSCHAUEN; gesehen = 0; aktiv = -1; abstandCm = 0; }

 private:
  float gPan = 0, gTilt = 0, groesse = 0;          // angesehenes Gesicht im Raum
  float staerke = 0, spitze = 0;
  int gesehen = 0;
  uint32_t letzterBlick = 0, naechsterBlick = 0;

  static float bogen(float g) { return g * 0.01745329f; }
  static float klemme(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }

  static void richtung(const Fund &f, int b, int h, float pan, float tilt, float &p, float &t) {
    p = pan - atanf((f.x - b / 2.0f) / BRENNWEITE) / 0.01745329f / cosf(bogen(tilt));
    t = tilt + atanf((h / 2.0f - f.y) / BRENNWEITE) / 0.01745329f;
  }

  void uebernehmen(const Fund &f, int b, int h, float pan, float tilt, float anteil) {
    float p, t;
    richtung(f, b, h, pan, tilt, p, t);
    if (anteil >= 1) { gPan = p; gTilt = t; groesse = f.groesse; }
    gPan += anteil * (p - gPan);
    gTilt += anteil * (t - gTilt);
    groesse += 0.5f * (f.groesse - groesse);
    abstandCm = cm(groesse);
    // Kleine Schwankungen ignorieren, sonst zittert der Kopf
    if (hypotf(gPan - zielPan, gTilt - zielTilt) > 1.5f) {
      zielPan = klemme(gPan, panMin, panMax);
      zielTilt = klemme(gTilt, tiltMin, tiltMax);
    }
  }

  void umherschauen(uint32_t jetzt, float z1, float z2) {
    if ((int32_t)(jetzt - naechsterBlick) < 0) return;
    naechsterBlick = jetzt + 2500 + (uint32_t)(z2 * 3500);
    if (umher) {
      zielPan = klemme((z1 * 2 - 1) * 40, panMin, panMax);
      zielTilt = klemme((z2 * 2 - 1) * 10 + 5, tiltMin, tiltMax);
    } else {
      zielPan = 0;
      zielTilt = 0;
    }
  }
};
