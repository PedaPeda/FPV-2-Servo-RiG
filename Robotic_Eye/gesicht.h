// Gesichtserkennung nach dem Verfahren "pico" von Nenad Markus (MIT-Lizenz,
// Copyright (c) 2013 Nenad Markus, https://github.com/nenadmarkus/pico).
// Findet nur Gesichter, die ungefaehr in die Kamera schauen.
// Face detection using the "pico" method. Finds only faces looking roughly at the camera.
#pragma once
#include <stdint.h>
#include <string.h>

struct Fund { float x, y, groesse, sicher; };   // Mitte, Breite (Bildpunkte), Trefferstaerke

class Gesichtsfinder {
 public:
  // daten: 4-Byte-ausgerichtet
  void laden(const uint32_t *daten) {
    const int8_t *b = (const int8_t *)daten;
    memcpy(&tiefe_, b + 8, 4);
    memcpy(&baeume_, b + 12, 4);
    baum_ = b + 16;
  }

  // Sucht in einem Graubild und schreibt hoechstens "platz" Gesichter, das groesste zuerst.
  // Searches a gray image and writes at most "platz" faces, the largest first.
  // Mit "um" sucht es nur rund um dieses Gesicht, das geht viel schneller.
  // With "um" it searches only around that face, which is much faster.
  int suchen(const uint8_t *bild, int breite, int hoehe, float minGroesse, float schwelle, Fund *aus, int platz,
             const Fund *um = nullptr) {
    anzahl_ = 0;
    float maxGroesse = breite < hoehe ? breite : hoehe;
    int x0 = 0, x1 = breite, y0 = 0, y1 = hoehe;
    if (um) {
      const float w = um->groesse * 0.6f + 8;
      x0 = (int)(um->x - w); x1 = (int)(um->x + w); y0 = (int)(um->y - w); y1 = (int)(um->y + w);
      if (um->groesse * 0.7f > minGroesse) minGroesse = um->groesse * 0.7f;
      if (um->groesse * 1.45f < maxGroesse) maxGroesse = um->groesse * 1.45f;
    }
    for (float gr = minGroesse; gr <= maxGroesse; gr *= 1.12f) {
      const int s = (int)gr, schritt = s / 11 > 1 ? s / 11 : 1, rand = s / 2 + 1;
      const int cAb = x0 > rand ? x0 : rand, cBis = x1 < breite - rand ? x1 : breite - rand;
      const int rBis = y1 < hoehe - rand ? y1 : hoehe - rand;
      for (int r = y0 > rand ? y0 : rand; r <= rBis; r += schritt)
        for (int c = cAb; c <= cBis; c += schritt) {
          const float q = pruefen(r, c, s, bild, breite);
          if (q > 0 && anzahl_ < MAX) roh_[anzahl_++] = {(float)c, (float)r, (float)s, q};
        }
    }
    return zusammenfassen(schwelle, aus, platz);
  }

 private:
  static const int MAX = 200;
  int32_t tiefe_ = 0, baeume_ = 0;
  const int8_t *baum_ = nullptr;
  Fund roh_[MAX];
  bool weg_[MAX];
  int anzahl_ = 0;

  float pruefen(int r, int c, int s, const uint8_t *bild, int breite) const {
    const int n = 1 << tiefe_;
    const int8_t *b = baum_;
    float summe = 0, grenze = 0;
    r *= 256;
    c *= 256;
    for (int i = 0; i < baeume_; i++) {
      const int8_t *k = b - 4;                     // Knoten zaehlen ab 1
      int idx = 1;
      for (int j = 0; j < tiefe_; j++) {
        const int8_t *q = k + 4 * idx;
        const uint8_t p1 = bild[((r + q[0] * s) >> 8) * breite + ((c + q[1] * s) >> 8)];
        const uint8_t p2 = bild[((r + q[2] * s) >> 8) * breite + ((c + q[3] * s) >> 8)];
        idx = 2 * idx + (p1 <= p2);
      }
      const float *blatt = (const float *)(b + 4 * (n - 1));
      summe += blatt[idx - n];
      grenze = blatt[n];
      if (summe <= grenze) return -1;
      b = (const int8_t *)(blatt + n + 1);
    }
    return summe - grenze;
  }

  static float ueberdeckung(const Fund &a, const Fund &b) {
    const float ow = grenze0((a.groesse + b.groesse) / 2 - betrag(a.x - b.x), a, b);
    const float oh = grenze0((a.groesse + b.groesse) / 2 - betrag(a.y - b.y), a, b);
    const float o = ow * oh;
    return o / (a.groesse * a.groesse + b.groesse * b.groesse - o);
  }
  static float betrag(float v) { return v < 0 ? -v : v; }
  static float grenze0(float v, const Fund &a, const Fund &b) {
    const float m = a.groesse < b.groesse ? a.groesse : b.groesse;
    return v < 0 ? 0 : (v > m ? m : v);
  }

  int zusammenfassen(float schwelle, Fund *aus, int platz) {
    int n = 0;
    for (int i = 0; i < anzahl_; i++) weg_[i] = false;
    for (int i = 0; i < anzahl_; i++) {
      if (weg_[i]) continue;
      float x = 0, y = 0, g = 0, q = 0;
      const Fund kern = roh_[i];
      for (int j = i; j < anzahl_; j++) {
        if (weg_[j] || ueberdeckung(kern, roh_[j]) < 0.2f) continue;
        weg_[j] = true;
        const float w = roh_[j].sicher;
        x += roh_[j].x * w; y += roh_[j].y * w; g += roh_[j].groesse * w; q += w;
      }
      if (q < schwelle) continue;
      Fund f = {x / q, y / q, g / q, q};
      int p = n < platz ? n++ : platz;
      while (p > 0 && aus[p - 1].groesse < f.groesse) { if (p < platz) aus[p] = aus[p - 1]; p--; }
      if (p < platz) aus[p] = f;
    }
    return n;
  }
};
