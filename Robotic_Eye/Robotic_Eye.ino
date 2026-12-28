// ROBOTIC EYE
// DE: Ein Roboterauge, das Menschen ansieht. Kommt jemand nah heran und schaut her, folgt es
//     ihm, bis er wegschaut oder geht. Alles laeuft auf dem ESP32. Es speichert keine Bilder
//     und erkennt nicht, wer jemand ist.
// EN: A robot eye that looks at people. If someone comes close and looks at it, it follows them
//     until they look away or leave. Everything runs on the ESP32. It stores no images and
//     does not recognize who someone is.
//
// ARDUINO IDE, Werkzeuge / Tools:
//   Board:            "ESP32S3 Dev Module"   (esp32 by Espressif, 3.3.x)
//   USB CDC On Boot:  "Disabled"             (Buchse/port UART, TTL, COM)
//   Partition Scheme: "Huge APP (3MB No OTA/1MB SPIFFS)"
//   PSRAM:            "OPI PSRAM"            (noetig / required)
//   DE: Keine weitere Bibliothek noetig.  EN: No extra library needed.
//
// BOARD: ESP32-S3-CAM / ESP32-S3-WROOM CAM N16R8
// KAMERA / CAMERA: OV5640 oder/or OV2640, wird automatisch erkannt / detected automatically
//
// ANSCHLUSS / WIRING
//   5 V  -> Servo rot/red (beide/both) + ESP32 5V
//   GND  -> Servo braun/brown (beide/both) + ESP32 GND
//   GPIO 21 -> Servo orange, unten/bottom: Schwenken/pan
//   GPIO 47 -> Servo orange, oben/top: Neigen/tilt
//   DE: 5 V mit mindestens 2 A. USB und externe 5 V nie gleichzeitig anschliessen.
//   EN: 5 V, at least 2 A. Never connect USB and external 5 V at the same time.
//
// HANDY / PHONE
//   DE: WLAN "Robotic-Eye" verbinden, https://192.168.4.1 oeffnen, Warnung bestaetigen.
//   EN: Join the Wi-Fi "Robotic-Eye", open https://192.168.4.1, accept the warning.
//
// Gesichtserkennung / face detection: "pico" by Nenad Markus, MIT License, siehe/see gesicht_daten.h

#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include <esp_https_server.h>
#include <esp_camera.h>
#include "gesicht.h"
#include "gesicht_daten.h"
#include "verhalten.h"
#include "seite.h"
#include "zertifikat.h"

// ---------- Einstellungen / Settings ----------
// DE: Bitte ein eigenes Passwort eintragen, mindestens 8 Zeichen.
// EN: Please set your own password, at least 8 characters.
const char *WLAN_NAME     = "Robotic-Eye";
const char *WLAN_PASSWORT = "change-me-123";
const int   WLAN_KANAL    = 6;                // 1, 6, 11

const int   PIN_PAN = 21, PIN_TILT = 47;
const float US_PRO_GRAD = 10.0f;              // SG90: Puls pro Grad / pulse per degree
const float PAN_MIN = -80, PAN_MAX = 80, TILT_MIN = -40, TILT_MAX = 55;
// DE: Alles andere stellst du in der App ein, es bleibt gespeichert.
// EN: Everything else is set in the app and stays saved.
// -----------------------------------

const int      PIN_LED = 48;                  // gruen/green: sieht jemanden an/looking at someone, blau/blue: Handy/phone, rot/red: Fehler/error
const int      US_MIN = 600, US_MAX = 2400;
const uint32_t PWM_HZ = 50;
const uint8_t  PWM_BITS = 14;
const uint32_t IPHONE_TIMEOUT_MS = 500;
const uint32_t NACHLAUF_MS = 120;             // Verzoegerung von Kamera und Servos / camera and servo lag
const float    SCHWELLE_NEU = 6, SCHWELLE_FOLGEN = 2.5f;

struct Regler { const char *name; int wert, von, bis; };
enum { NAEHE, TEMPO, UMHER, AKTIV, DREH, SPIEGEL, PANUM, TILTUM, PANM, TILTM, REGLER_ANZAHL };
// DE: "aktiv" 0: Beim ersten Start steht das Auge still in der Mitte, bis du auf Starten tippst.
// EN: "aktiv" 0: On first start the eye rests in the center until you tap Start.
Regler regler[REGLER_ANZAHL] = {
  {"naehe", 110, 40, 130}, {"tempo", 140, 40, 300}, {"umher", 1, 0, 1},   {"aktiv", 0, 0, 1},
  {"dreh", 0, 0, 270},     {"spiegel", 0, 0, 1},    {"panum", 0, 0, 1},   {"tiltum", 0, 0, 1},
  {"panm", 0, -20, 20},    {"tiltm", 0, -20, 20}};

struct Achse { int pin; float grad, tempo; };
Achse pan = {PIN_PAN, 0, 0}, tilt = {PIN_TILT, 0, 0};

struct Lage {                                 // Ergebnis der Bildauswertung / image analysis result
  Zustand zustand; float zielPan, zielTilt, cm, fps; int anzahl, aktiv; float g[4][4];
};

portMUX_TYPE sperre = portMUX_INITIALIZER_UNLOCKED;
Lage lage = {};
float iphonePan = 0, iphoneTilt = 0;
uint32_t sitzung = 0, nummer = 0, iphoneMs = 0;
bool jeIphone = false, speichern = false, kameraOk = false;
uint32_t speichernMs = 0, letzterSchrittMs = 0;
const int VERLAUF = 32;
float verlaufPan[VERLAUF], verlaufTilt[VERLAUF];
uint32_t verlaufNr = 0;
Preferences speicher;
QueueHandle_t bildAuftraege = nullptr;
Gesichtsfinder finder;
Verhalten verhalten;
uint8_t grau[160 * 120];

int einstellung(int i) { return regler[i].wert; }

bool iphoneAktiv() {
  portENTER_CRITICAL(&sperre);
  const bool ja = jeIphone && millis() - iphoneMs < IPHONE_TIMEOUT_MS;
  portEXIT_CRITICAL(&sperre);
  return ja;
}

// ---------- Sehen / Seeing ----------

// DE: RGB565 mit 320x240 in ein aufrechtes Graubild mit halber Groesse umrechnen
// EN: Turn a 320x240 RGB565 image into an upright gray image of half the size
void inGrau(const uint8_t *rgb, int breite, int hoehe, int dreh, bool spiegel) {
  for (int y = 0; y < hoehe; y++)
    for (int x = 0; x < breite; x++) {
      const int u = spiegel ? breite - 1 - x : x;
      int sx = u, sy = y;
      if (dreh == 90)  { sx = y;        sy = 119 - u; }
      if (dreh == 180) { sx = 159 - u;  sy = 119 - y; }
      if (dreh == 270) { sx = 159 - y;  sy = u; }
      const uint8_t *p = rgb + (sy * 2 * 320 + sx * 2) * 2;
      int summe = 0;
      const int stellen[2] = {0, 642};        // zwei Punkte / two pixels, diagonal
      for (int s : stellen) {
        const int hoch = p[s], tief = p[s + 1];
        summe += (hoch & 0xF8) * 77 + (((hoch & 7) << 5) | ((tief & 0xE0) >> 3)) * 150 + ((tief & 0x1F) << 3) * 29;
      }
      grau[y * breite + x] = summe >> 9;
    }
}

void sehenAufgabe(void *) {
  uint32_t zaehler = 0, letzteMs = millis();
  float fps = 0;
  while (true) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) { delay(50); continue; }
    const int dreh = einstellung(DREH);
    const bool hochkant = dreh == 90 || dreh == 270;
    const int b = hochkant ? 120 : 160, h = hochkant ? 160 : 120;
    portENTER_CRITICAL(&sperre);
    const uint32_t n0 = verlaufNr;
    const uint32_t zurueck = NACHLAUF_MS / 10 < n0 ? NACHLAUF_MS / 10 : n0;
    const float bPan = verlaufPan[(n0 - zurueck) % VERLAUF], bTilt = verlaufTilt[(n0 - zurueck) % VERLAUF];
    portEXIT_CRITICAL(&sperre);
    const bool gut = fb->format == PIXFORMAT_RGB565 && fb->len >= 320 * 240 * 2;
    if (gut) inGrau(fb->buf, b, h, dreh, einstellung(SPIEGEL));
    esp_camera_fb_return(fb);
    if (!gut) { delay(50); continue; }

    const bool selbst = einstellung(AKTIV) && !iphoneAktiv();
    if (!selbst) verhalten.pause();
    verhalten.naeheCm = einstellung(NAEHE);
    verhalten.umher = einstellung(UMHER);

    // DE: Beim Folgen nur rund um das Gesicht suchen, jedes fuenfte Mal ueberall
    // EN: While following, search only around the face, every fifth time everywhere
    Fund f[4], um;
    const bool folgt = selbst && verhalten.zustand != UMSCHAUEN;
    const bool nah = folgt && verhalten.erwartet(bPan, bTilt, b, h, um) && zaehler % 5;
    const int n = finder.suchen(grau, b, h, 22, folgt ? SCHWELLE_FOLGEN : SCHWELLE_NEU, f, 4, nah ? &um : nullptr);
    if (selbst) verhalten.bild(millis(), f, n, b, h, bPan, bTilt, random(1000) / 999.0f, random(1000) / 999.0f);

    zaehler++;
    const uint32_t jetzt = millis();
    fps += 0.1f * (1000.0f / (jetzt - letzteMs + 1) - fps);
    letzteMs = jetzt;
    portENTER_CRITICAL(&sperre);
    lage.zustand = verhalten.zustand;
    lage.zielPan = verhalten.zielPan;
    lage.zielTilt = verhalten.zielTilt;
    lage.cm = verhalten.abstandCm;
    lage.fps = fps;
    lage.anzahl = n;
    lage.aktiv = selbst ? verhalten.aktiv : -1;
    for (int i = 0; i < n; i++) {
      lage.g[i][0] = f[i].x / b;
      lage.g[i][1] = f[i].y / h;
      lage.g[i][2] = f[i].groesse / b;
      lage.g[i][3] = f[i].groesse / h;
    }
    portEXIT_CRITICAL(&sperre);
    delay(2);
  }
}

bool kameraStarten() {
  if (!psramFound()) {
    Serial.println("PSRAM fehlt / missing: Werkzeuge/Tools > PSRAM > \"OPI PSRAM\"");
    return false;
  }
  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_7;            // getrennt von den Servos / kept away from the servos
  c.ledc_timer = LEDC_TIMER_3;
  c.pin_d0 = 11; c.pin_d1 = 9;  c.pin_d2 = 8;  c.pin_d3 = 10;
  c.pin_d4 = 12; c.pin_d5 = 18; c.pin_d6 = 17; c.pin_d7 = 16;
  c.pin_xclk = 15; c.pin_pclk = 13; c.pin_vsync = 6; c.pin_href = 7;
  c.pin_sccb_sda = 4; c.pin_sccb_scl = 5;
  c.pin_pwdn = -1; c.pin_reset = -1;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = PIXFORMAT_RGB565;
  c.frame_size = FRAMESIZE_QVGA;
  c.jpeg_quality = 12;
  c.fb_count = 3;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;
  if (esp_camera_init(&c) != ESP_OK) {
    Serial.println("Kamera startet nicht: Flachkabel pruefen / camera failed: check the ribbon cable");
    return false;
  }
  const sensor_t *s = esp_camera_sensor_get();
  if (s) Serial.printf("Kamera / camera: %s\n", s->id.PID == OV5640_PID ? "OV5640" : s->id.PID == OV2640_PID ? "OV2640" : "andere / other");
  return true;
}

// ---------- Webseite / Web page ----------

esp_err_t seiteSenden(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, SEITE, sizeof(SEITE) - 1);
}

void antwortFehler(httpd_req_t *req) {
  httpd_resp_set_status(req, "503 Service Unavailable");
  httpd_resp_send(req, nullptr, 0);
}

// DE: Eigene Aufgabe, damit das Verpacken der Bilder nichts anderes aufhaelt
// EN: Own task, so packing images does not hold up anything else
void bildAufgabe(void *) {
  httpd_req_t *req;
  while (true) {
    if (xQueueReceive(bildAuftraege, &req, portMAX_DELAY) != pdTRUE) continue;
    uint8_t *jpg = nullptr;
    size_t laenge = 0;
    camera_fb_t *fb = esp_camera_fb_get();
    bool ok = false;
    if (fb) {
      ok = fmt2jpg(fb->buf, fb->len, fb->width, fb->height, fb->format, 60, &jpg, &laenge);
      esp_camera_fb_return(fb);
    }
    if (ok) {
      httpd_resp_set_type(req, "image/jpeg");
      httpd_resp_set_hdr(req, "Cache-Control", "no-store");
      httpd_resp_send(req, (const char *)jpg, laenge);
    } else {
      antwortFehler(req);
    }
    free(jpg);
    httpd_req_async_handler_complete(req);
  }
}

esp_err_t bildAnfordern(httpd_req_t *req) {
  if (!kameraOk || uxQueueSpacesAvailable(bildAuftraege) == 0) {
    antwortFehler(req);
    return ESP_OK;
  }
  httpd_req_t *kopie = nullptr;
  if (httpd_req_async_handler_begin(req, &kopie) != ESP_OK) return ESP_FAIL;
  if (xQueueSend(bildAuftraege, &kopie, 0) != pdTRUE) {
    antwortFehler(kopie);
    httpd_req_async_handler_complete(kopie);
  }
  return ESP_OK;
}

esp_err_t lageSenden(httpd_req_t *req) {
  portENTER_CRITICAL(&sperre);
  const Lage l = lage;
  portEXIT_CRITICAL(&sperre);
  const char *z = iphoneAktiv() ? "iphone" : !einstellung(AKTIV) ? "pause"
                : l.zustand == ANSEHEN ? "an" : l.zustand == HALTEN ? "halten" : "um";
  char t[700];
  int n = snprintf(t, sizeof(t), "{\"z\":\"%s\",\"kam\":%d,\"cm\":%.0f,\"fps\":%.1f,\"a\":%d,\"g\":[",
                   z, kameraOk ? 1 : 0, l.cm, l.fps, l.aktiv);
  for (int i = 0; i < l.anzahl && i < 4; i++)
    n += snprintf(t + n, sizeof(t) - n, "%s[%.3f,%.3f,%.3f,%.3f]", i ? "," : "", l.g[i][0], l.g[i][1], l.g[i][2], l.g[i][3]);
  n += snprintf(t + n, sizeof(t) - n, "],\"e\":{");
  for (int i = 0; i < REGLER_ANZAHL; i++)
    n += snprintf(t + n, sizeof(t) - n, "%s\"%s\":%d", i ? "," : "", regler[i].name, regler[i].wert);
  n += snprintf(t + n, sizeof(t) - n, "}}");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, t, n);
}

bool textLesen(httpd_req_t *req, char *text, size_t platz) {
  if (req->content_len == 0 || req->content_len >= platz) return false;
  size_t da = 0;
  while (da < req->content_len) {
    const int n = httpd_req_recv(req, text + da, req->content_len - da);
    if (n <= 0) return false;
    da += n;
  }
  text[da] = 0;
  return true;
}

esp_err_t kurzAntworten(httpd_req_t *req, bool ok) {
  // In einem Stueck senden, das ist schneller / one packet keeps latency low
  const char *a = ok ? "HTTP/1.1 204 No Content\r\n\r\n" : "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n";
  const int laenge = strlen(a);
  return httpd_send(req, a, laenge) == laenge ? ESP_OK : ESP_FAIL;
}

// "name=value"
esp_err_t einstellen(httpd_req_t *req) {
  char text[64];
  if (!textLesen(req, text, sizeof(text))) return ESP_FAIL;
  char *gleich = strchr(text, '=');
  bool ok = false;
  if (gleich) {
    *gleich = 0;
    char *ende;
    const long wert = strtol(gleich + 1, &ende, 10);
    for (int i = 0; i < REGLER_ANZAHL; i++) {
      Regler &r = regler[i];
      if (strcmp(text, r.name) != 0 || ende == gleich + 1 || *ende || wert < r.von || wert > r.bis) continue;
      if (i == DREH && wert % 90) continue;
      r.wert = wert;
      speichern = true;
      speichernMs = millis();
      ok = true;
    }
  }
  return kurzAntworten(req, ok);
}

// "session,number,pan,tilt", Winkel in 1/100 Grad / angles in 1/100 degree
esp_err_t iphoneEmpfangen(httpd_req_t *req) {
  char text[64];
  if (!textLesen(req, text, sizeof(text))) return ESP_FAIL;
  unsigned long s, n;
  int p, t;
  const bool ok = sscanf(text, "%lu,%lu,%d,%d", &s, &n, &p, &t) == 4 &&
                  p >= -18000 && p <= 18000 && t >= -9000 && t <= 9000;
  if (ok) {
    portENTER_CRITICAL(&sperre);
    if (!jeIphone || s != sitzung || n > nummer) {
      sitzung = s;
      nummer = n;
      iphonePan = p / 100.0f;
      iphoneTilt = t / 100.0f;
      iphoneMs = millis();
      jeIphone = true;
    }
    portEXIT_CRITICAL(&sperre);
  }
  return kurzAntworten(req, ok);
}

void fehler(const char *text) {
  while (true) {
    Serial.println(text);
    for (int i = 0; i < 10; i++) { rgbLedWrite(PIN_LED, i % 2 ? 20 : 0, 0, 0); delay(100); }
  }
}

void serverStarten() {
  static httpd_handle_t server = nullptr;
  httpd_ssl_config_t conf = HTTPD_SSL_CONFIG_DEFAULT();
  static Zertifikat z;
  if (!z.laden()) fehler("Zertifikat fehlt / could not create certificate");
  conf.servercert = z.cert;
  conf.servercert_len = z.certLen;
  conf.prvtkey_pem = z.key;
  conf.prvtkey_len = z.keyLen;
  conf.httpd.max_open_sockets = 5;
  conf.httpd.lru_purge_enable = true;
  if (httpd_ssl_start(&server, &conf) != ESP_OK) fehler("Webserver startet nicht / web server failed");

  const struct { const char *pfad; httpd_method_t art; esp_err_t (*wer)(httpd_req_t *); } wege[] = {
    {"/", HTTP_GET, seiteSenden}, {"/bild", HTTP_GET, bildAnfordern}, {"/lage", HTTP_GET, lageSenden},
    {"/set", HTTP_POST, einstellen}, {"/w", HTTP_POST, iphoneEmpfangen}};
  for (const auto &w : wege) {
    httpd_uri_t u = {};
    u.uri = w.pfad;
    u.method = w.art;
    u.handler = w.wer;
    httpd_register_uri_handler(server, &u);
  }
}

// ---------- Bewegen / Moving ----------

void stellen(const Achse &a, bool umgekehrt, int mitteGrad) {
  const float us = constrain(1500 + mitteGrad * US_PRO_GRAD + (umgekehrt ? -a.grad : a.grad) * US_PRO_GRAD,
                             (float)US_MIN, (float)US_MAX);
  ledcWrite(a.pin, (uint32_t)lroundf(us * PWM_HZ * (1 << PWM_BITS) / 1e6f));
}

// DE: Weich anfahren und abbremsen, damit es lebendig aussieht
// EN: Start and stop smoothly, so it looks alive
void bewegen(Achse &a, float ziel, float von, float bis, float maxTempo, float dt) {
  ziel = constrain(ziel, von, bis);
  const float wunsch = constrain((ziel - a.grad) * 7, -maxTempo, maxTempo);
  const float aenderung = maxTempo * 6.5f * dt;
  a.tempo += constrain(wunsch - a.tempo, -aenderung, aenderung);
  a.grad = constrain(a.grad + a.tempo * dt, von, bis);
}

void setup() {
  Serial.begin(115200);
  rgbLedWrite(PIN_LED, 0, 0, 0);
  speicher.begin("roboteye", false);
  for (Regler &r : regler) {
    const int w = speicher.getInt(r.name, r.wert);
    if (w >= r.von && w <= r.bis) r.wert = w;
  }
  verhalten.panMin = PAN_MIN; verhalten.panMax = PAN_MAX;
  verhalten.tiltMin = TILT_MIN; verhalten.tiltMax = TILT_MAX;

  if (!ledcAttach(PIN_PAN, PWM_HZ, PWM_BITS) || !ledcAttach(PIN_TILT, PWM_HZ, PWM_BITS))
    fehler("Servo-Ausgang startet nicht / servo output failed");
  stellen(pan, einstellung(PANUM), einstellung(PANM));
  delay(300);                                 // nacheinander / one by one, easier on the supply
  stellen(tilt, einstellung(TILTUM), einstellung(TILTM));

  finder.laden(GESICHT_DATEN);
  kameraOk = kameraStarten();
  if (kameraOk) {
    bildAuftraege = xQueueCreate(1, sizeof(httpd_req_t *));
    kameraOk = bildAuftraege &&
               xTaskCreatePinnedToCore(bildAufgabe, "bild", 8192, nullptr, 2, nullptr, 0) == pdPASS &&
               xTaskCreatePinnedToCore(sehenAufgabe, "sehen", 8192, nullptr, 1, nullptr, 1) == pdPASS;
  }

  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP(WLAN_NAME, WLAN_PASSWORT, WLAN_KANAL, 0, 2)) fehler("WLAN startet nicht / Wi-Fi failed");
  WiFi.setSleep(false);
  serverStarten();
  letzterSchrittMs = millis();
  Serial.println("Bereit / ready: WLAN verbinden / join the Wi-Fi, https://192.168.4.1");
}

void loop() {
  const uint32_t jetzt = millis();
  if (jetzt - letzterSchrittMs < 10) { delay(1); return; }
  const float dt = min((jetzt - letzterSchrittMs) / 1000.0f, 0.05f);
  letzterSchrittMs = jetzt;

  const bool iphone = iphoneAktiv();
  portENTER_CRITICAL(&sperre);
  const Lage l = lage;
  const float iPan = iphonePan, iTilt = iphoneTilt;
  portEXIT_CRITICAL(&sperre);

  float zPan = 0, zTilt = 0, tempo = einstellung(TEMPO);
  if (iphone) { zPan = iPan; zTilt = iTilt; tempo = 400; }
  else if (einstellung(AKTIV) && kameraOk) { zPan = l.zielPan; zTilt = l.zielTilt; }
  bewegen(pan, zPan, PAN_MIN, PAN_MAX, tempo, dt);
  bewegen(tilt, zTilt, TILT_MIN, TILT_MAX, tempo, dt);
  stellen(pan, einstellung(PANUM), einstellung(PANM));
  stellen(tilt, einstellung(TILTUM), einstellung(TILTM));

  portENTER_CRITICAL(&sperre);
  verlaufNr++;
  verlaufPan[verlaufNr % VERLAUF] = pan.grad;
  verlaufTilt[verlaufNr % VERLAUF] = tilt.grad;
  portEXIT_CRITICAL(&sperre);

  static int farbe = -1;
  const int neu = iphone ? 2 : (einstellung(AKTIV) && l.zustand == ANSEHEN) ? 1 : 0;
  if (neu != farbe) { farbe = neu; rgbLedWrite(PIN_LED, 0, neu == 1 ? 20 : 0, neu == 2 ? 20 : 0); }

  if (speichern && jetzt - speichernMs > 1500) {
    speichern = false;
    for (const Regler &r : regler)
      if (speicher.getInt(r.name, r.wert + 1) != r.wert) speicher.putInt(r.name, r.wert);
  }

  static uint32_t letzteAusgabe = 0;
  if (jetzt - letzteAusgabe > 1000) {
    letzteAusgabe = jetzt;
    Serial.printf("State %d  Faces %d  %.1f fps  Pan %.0f  Tilt %.0f  Heap %u\n",
                  (int)l.zustand, l.anzahl, l.fps, pan.grad, tilt.grad, (unsigned)ESP.getFreeHeap());
  }
}
