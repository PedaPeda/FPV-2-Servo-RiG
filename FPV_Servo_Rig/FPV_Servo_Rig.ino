// FPV SERVO RIG
// DE: Schwenk-Neige-Rig mit 2x SG90. Das Handy ist der Headtracker, ein ESP32-S3 genuegt.
//     Er macht ein eigenes WLAN auf und zeigt die App als Webseite (Deutsch/Englisch).
// EN: Pan-tilt rig with 2x SG90. Your phone is the head tracker, one ESP32-S3 is all you need.
//     It opens its own Wi-Fi and serves the app as a web page (German/English).
//
// ARDUINO IDE, Werkzeuge / Tools:
//   Board:            "ESP32S3 Dev Module"   (esp32 by Espressif, 3.3.x)
//   USB CDC On Boot:  "Disabled"             (Buchse/port UART, TTL, COM)
//   Partition Scheme: "Huge APP (3MB No OTA/1MB SPIFFS)"
//   DE: Keine weitere Bibliothek noetig.  EN: No extra library needed.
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
//   DE: WLAN "FPV-Servo-Rig" verbinden, https://192.168.4.1 oeffnen, Warnung bestaetigen.
//   EN: Join the Wi-Fi "FPV-Servo-Rig", open https://192.168.4.1, accept the warning.

#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include <esp_https_server.h>
#include <esp_random.h>
#include <mbedtls/asn1write.h>
#include <mbedtls/ecp.h>
#include <mbedtls/oid.h>
#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>

// ---------- Einstellungen / Settings ----------
// DE: Bitte ein eigenes Passwort eintragen, mindestens 8 Zeichen.
// EN: Please set your own password, at least 8 characters.
const char *WLAN_NAME     = "FPV-Servo-Rig";
const char *WLAN_PASSWORT = "change-me-123";
const int   WLAN_KANAL    = 6;                // 1, 6, 11

struct Achse {
  int   pin;
  int   mitteUs;     // Mitte, center: 1350..1650
  float usProGrad;   // ca. 10; minus = umgekehrt, reversed
  float minGrad;
  float maxGrad;
  float grad;        // aktuell, current
};

// DE: Pin, Mitte, Richtung, kleinster und groesster Winkel. Das Rig schafft +-90 und -45..60 Grad,
//     hier etwas weniger, damit die Servos nicht am Anschlag brummen.
// EN: Pin, center, direction, smallest and largest angle. The rig can do +-90 and -45..60 degrees,
//     a bit less here so the servos never push against their end stops.
Achse pan  = {21, 1500, 10.0f, -80, 80, 0};
Achse tilt = {47, 1500, 10.0f, -40, 55, 0};

const int PIN_LED = 48;                     // RGB-LED: gruen/green = verbunden/connected, rot/red blinkend = Fehler/error
// -----------------------------------

const float    TEMPO_NORMAL    = 500;       // Grad/s, degrees/s
const float    TEMPO_ZUR_MITTE = 60;
const uint32_t FUNK_TIMEOUT_MS = 500;
const int      US_MIN = 600, US_MAX = 2400; // SG90 Grenzen, limits
const uint32_t PWM_HZ = 50;
const uint8_t  PWM_BITS = 14;

// ---------- Zertifikat / certificate ----------
// DE: Erzeugt beim ersten Start ein eigenes HTTPS-Zertifikat und merkt es sich.
//     So hat jedes Geraet seinen eigenen geheimen Schluessel.
// EN: Creates its own HTTPS certificate on first start and stores it.
//     That way every device has its own secret key.

struct Zertifikat {
  uint8_t cert[700], key[200];
  size_t certLen = 0, keyLen = 0;

  bool laden() {                              // load or create
    const String stand = String(__DATE__);    // DE: neu hochladen = neues Datum / EN: new upload = new date
    Preferences p;
    p.begin("tls", false);
    if (p.getString("stand", "") == stand) {
      certLen = p.getBytes("cert", cert, sizeof(cert));
      keyLen = p.getBytes("key", key, sizeof(key));
    }
    if (certLen == 0 || keyLen == 0) {
      TaskHandle_t ich = xTaskGetCurrentTaskHandle();
      Auftrag a = {this, ich, false};
      // DE: eigene Aufgabe, weil das Rechnen viel Stapelspeicher braucht / EN: own task, needs a large stack
      if (xTaskCreate(aufgabe, "zertifikat", 12288, &a, 1, nullptr) != pdPASS) { p.end(); return false; }
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      if (!a.ok) { p.end(); return false; }
      p.putBytes("cert", cert, certLen);
      p.putBytes("key", key, keyLen);
      p.putString("stand", stand);
    }
    p.end();
    return true;
  }

 private:
  struct Auftrag { Zertifikat *z; TaskHandle_t wer; bool ok; };

  static void aufgabe(void *q) {
    Auftrag *a = (Auftrag *)q;
    a->ok = a->z->erzeugen();
    xTaskNotifyGive(a->wer);
    vTaskDelete(nullptr);
  }

  static int zufall(void *, unsigned char *p, size_t n) { esp_fill_random(p, n); return 0; }

  // Days since 1970-01-01 <-> date (proleptic Gregorian calendar)
  static long tage(int j, int m, int t) {
    j -= m <= 2;
    const long e = j / 400, y = j - e * 400, d = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + t - 1;
    return e * 146097 + y * 365 + y / 4 - y / 100 + d - 719468;
  }
  static void datum(long z, char *aus) {
    z += 719468;
    const long e = z / 146097, d = z - e * 146097, y = (d - d / 1460 + d / 36524 - d / 146096) / 365;
    const long n = d - (365 * y + y / 4 - y / 100), k = (5 * n + 2) / 153;
    const int t = n - (153 * k + 2) / 5 + 1, m = k < 10 ? k + 3 : k - 9;
    snprintf(aus, 16, "%04ld%02d%02d000000", (y + e * 400 + (m <= 2)) % 10000, m, t);
  }

  bool erzeugen() {
    char von[16], bis[16];
    const char *monate = "JanFebMarAprMayJunJulAugSepOctNovDec", *d = __DATE__;   // "Dec 28 2026"
    const char mon[4] = {d[0], d[1], d[2], 0};
    const long heute = tage(atoi(d + 7), (strstr(monate, mon) - monate) / 3 + 1, atoi(d + 4));
    datum(heute - 1, von);
    datum(heute + 819, bis);                  // Safari: 825 days at most

    mbedtls_pk_context pk;
    mbedtls_x509write_cert crt;
    mbedtls_pk_init(&pk);
    mbedtls_x509write_crt_init(&crt);
    uint8_t nummer[16];
    esp_fill_random(nummer, sizeof(nummer));
    nummer[0] = (nummer[0] & 0x7F) | 0x01;
    uint8_t ip[4] = {192, 168, 4, 1};
    mbedtls_x509_san_list san = {};
    san.node.type = MBEDTLS_X509_SAN_IP_ADDRESS;
    san.node.san.unstructured_name.p = ip;
    san.node.san.unstructured_name.len = sizeof(ip);
    mbedtls_asn1_sequence zweck = {};
    zweck.buf.tag = MBEDTLS_ASN1_OID;
    zweck.buf.p = (unsigned char *)MBEDTLS_OID_SERVER_AUTH;
    zweck.buf.len = MBEDTLS_OID_SIZE(MBEDTLS_OID_SERVER_AUTH);

    bool ok = mbedtls_pk_setup(&pk, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)) == 0 &&
              mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(pk), zufall, nullptr) == 0;
    if (ok) {
      mbedtls_x509write_crt_set_version(&crt, MBEDTLS_X509_CRT_VERSION_3);
      mbedtls_x509write_crt_set_md_alg(&crt, MBEDTLS_MD_SHA256);
      mbedtls_x509write_crt_set_subject_key(&crt, &pk);
      mbedtls_x509write_crt_set_issuer_key(&crt, &pk);
      ok = mbedtls_x509write_crt_set_serial_raw(&crt, nummer, sizeof(nummer)) == 0 &&
           mbedtls_x509write_crt_set_validity(&crt, von, bis) == 0 &&
           mbedtls_x509write_crt_set_subject_name(&crt, "CN=192.168.4.1") == 0 &&
           mbedtls_x509write_crt_set_issuer_name(&crt, "CN=192.168.4.1") == 0 &&
           mbedtls_x509write_crt_set_basic_constraints(&crt, 0, -1) == 0 &&
           mbedtls_x509write_crt_set_subject_alternative_name(&crt, &san) == 0 &&
           mbedtls_x509write_crt_set_ext_key_usage(&crt, &zweck) == 0;
    }
    if (ok) {                                 // DE/EN: mbedtls writes to the end of the buffer
      const int c = mbedtls_x509write_crt_der(&crt, cert, sizeof(cert), zufall, nullptr);
      const int k = mbedtls_pk_write_key_der(&pk, key, sizeof(key));
      ok = c > 0 && k > 0;
      if (ok) {
        memmove(cert, cert + sizeof(cert) - c, c);
        memmove(key, key + sizeof(key) - k, k);
        certLen = c;
        keyLen = k;
      }
    }
    mbedtls_x509write_crt_free(&crt);
    mbedtls_pk_free(&pk);
    return ok;
  }
};

// ---------- Webseite / web page ----------
static const char SEITE[] =
  "<!DOCTYPE html>\n"
  "<html lang=\"de\"><head><meta charset=\"utf-8\">\n"
  "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1,viewport-fit=cover,user-scalable=no\">\n"
  "<meta name=\"referrer\" content=\"no-referrer\"><meta name=\"apple-mobile-web-app-title\" content=\"FPV Rig\">\n"
  "<link rel=\"icon\" href=\"data:,\"><title>FPV Servo Rig</title>\n"
  "<style>\n"
  ":root{--bg:#f1f4f3;--card:#fff;--ink:#14302f;--soft:#5b6f6d;--line:#d3dcda;--teal:#1a6b70;--go:#c4501a}\n"
  "@media(prefers-color-scheme:dark){:root{--bg:#0f1c1c;--card:#192a2a;--ink:#e8f0ee;--soft:#9db1ae;--line:#2f4544;--teal:#58b4b5;--go:#e2703a}}\n"
  "*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}\n"
  "body{margin:0;background:var(--bg);color:var(--ink);font:17px/1.35 -apple-system,system-ui,sans-serif;-webkit-user-select:none;user-select:none;touch-action:manipulation;\n"
  "padding:calc(14px + env(safe-area-inset-top)) 18px calc(18px + env(safe-area-inset-bottom));max-width:520px;margin:auto}\n"
  "header{display:flex;justify-content:space-between;align-items:baseline;gap:12px;margin-bottom:12px}\n"
  "h1{font-size:22px;margin:0}#status{font-size:15px;color:var(--soft);text-align:right}#status.ok{color:var(--teal);font-weight:600}#status.bad{color:var(--go);font-weight:600}\n"
  "#feld{position:relative;aspect-ratio:160/95;background:var(--card);border:1px solid var(--line);border-radius:14px;overflow:hidden}\n"
  "#feld i{position:absolute;background:var(--line)}#v{left:50%;top:0;bottom:0;width:1px}#h{left:0;right:0;top:57.9%;height:1px}\n"
  "#punkt{position:absolute;width:30px;height:30px;margin:-15px;border-radius:50%;background:var(--go);left:50%;top:57.9%}\n"
  ".werte{display:flex;gap:12px;margin:12px 0}.werte div{flex:1;font-size:15px;color:var(--soft)}\n"
  ".werte b{display:block;font-size:30px;color:var(--ink);font-variant-numeric:tabular-nums;font-weight:600}\n"
  "button{font:inherit;border:0;border-radius:14px;color:var(--ink);background:var(--card);border:1px solid var(--line);min-height:52px;width:100%;font-weight:600}\n"
  "#start{background:var(--go);border-color:var(--go);color:#fff;min-height:64px;font-size:20px}\n"
  "@media(prefers-color-scheme:dark){#start{color:#1c0d05}}\n"
  "#mitte{min-height:88px;font-size:22px;margin-top:10px}#mitte:active{border-color:var(--teal);color:var(--teal)}button:disabled{opacity:.45}\n"
  ".zeile{display:flex;justify-content:space-between;align-items:center;gap:14px;padding:12px 0;border-top:1px solid var(--line)}\n"
  "section{margin-top:16px}.wahl{display:flex;gap:8px}.wahl button{min-height:44px;padding:0 14px;width:auto;font-size:16px}\n"
  ".wahl button[aria-pressed=true]{border:2px solid var(--teal);color:var(--teal)}\n"
  "input[type=range]{width:48%;height:44px;accent-color:var(--teal)}#text{color:var(--soft);font-size:15px;margin:10px 0 0;min-height:42px}\n"
  ".spr{display:flex;gap:8px;margin:0 0 10px;justify-content:flex-end}.spr button{min-height:44px;width:auto;padding:0 14px;font-size:15px;border-radius:12px}.spr button[aria-pressed=true]{border:2px solid var(--teal);color:var(--teal)}\n"
  "</style></head><body>\n"
  "<div class=\"spr\" role=\"group\" aria-label=\"Sprache / Language\"><button id=\"de\" lang=\"de\">Deutsch</button><button id=\"en\" lang=\"en\">English</button></div>\n"
  "<header><h1>FPV Servo Rig</h1><span id=\"status\" role=\"status\"></span></header>\n"
  "<div id=\"feld\" aria-hidden=\"true\"><i id=\"v\"></i><i id=\"h\"></i><div id=\"punkt\"></div></div>\n"
  "<div class=\"werte\"><div><span data-t=\"pan\"></span><b id=\"wp\">0°</b></div><div><span data-t=\"tilt\"></span><b id=\"wt\">0°</b></div></div>\n"
  "<button id=\"start\"></button><button id=\"mitte\" disabled data-t=\"mitte\"></button>\n"
  "<p id=\"text\"></p>\n"
  "<section>\n"
  "<div class=\"zeile\"><span data-t=\"haltung\"></span><span class=\"wahl\"><button id=\"auf\" data-t=\"auf\"></button><button id=\"flach\" data-t=\"flach\"></button></span></div>\n"
  "<div class=\"zeile\"><label for=\"faktor\"><span data-t=\"faktor\"></span> <span id=\"wf\"></span></label><input id=\"faktor\" type=\"range\" min=\"0.5\" max=\"2\" step=\"0.1\"></div>\n"
  "<div class=\"zeile\"><span data-t=\"umk\"></span><span class=\"wahl\"><button id=\"up\" data-t=\"pan\"></button><button id=\"ut\" data-t=\"tilt\"></button></span></div>\n"
  "</section>\n"
  "<script>\n"
  "const $=id=>document.getElementById(id),D=Math.PI/180;\n"
  "const T={de:{pan:'Schwenken',tilt:'Neigen',mitte:'Mitte setzen',haltung:'Haltung',auf:'Aufrecht',flach:'Flach',faktor:'Verstärkung',umk:'Umkehren',start:'Starten',stop:'Anhalten',\n"
  "bereit:'Bereit',verb:'Verbinde …',ok:'Verbunden',weg:'Keine Verbindung',keine:'Keine Sensordaten',halt:'Angehalten',nein:'Kein Sensorzugriff',\n"
  "t0:'Tippe auf Starten und erlaube den Zugriff auf die Bewegungssensoren.',t1:'Das Rig fährt langsam zur Mitte.',t2:'Der Browser hat den Zugriff abgelehnt. Schließe den Tab, öffne https://192.168.4.1 neu und tippe auf Erlauben.',\n"
  "ta:'Halte das Handy aufrecht. Die Rückkamera zeigt, wohin das Rig schaut.',tf:'Halte das Handy flach. Die Oberkante zeigt, wohin das Rig schaut.'},\n"
  "en:{pan:'Pan',tilt:'Tilt',mitte:'Set center',haltung:'How you hold it',auf:'Upright',flach:'Flat',faktor:'Gain',umk:'Reverse',start:'Start',stop:'Stop',\n"
  "bereit:'Ready',verb:'Connecting …',ok:'Connected',weg:'No connection',keine:'No sensor data',halt:'Stopped',nein:'No sensor access',\n"
  "t0:'Tap Start and allow access to the motion sensors.',t1:'The rig is slowly returning to center.',t2:'The browser denied access. Close the tab, open https://192.168.4.1 again and tap Allow.',\n"
  "ta:'Hold the phone upright. The rear camera points where the rig looks.',tf:'Hold the phone flat. Its top edge points where the rig looks.'}};\n"
  "let meld=['bereit','',''],hin='t0';\n"
  "let L=(()=>{let l=null;try{l=localStorage.getItem('lang')}catch(e){}return l==='de'||l==='en'?l:/^de/i.test(navigator.language||'')?'de':'en'})();\n"
  "const t=k=>T[L][k];\n"
  "function sprache(l){if(l){L=l;try{localStorage.setItem('lang',l)}catch(e){}}\n"
  "  document.documentElement.lang=L;document.querySelectorAll('[data-t]').forEach(e=>e.textContent=t(e.dataset.t));document.querySelectorAll('[data-a]').forEach(e=>e.setAttribute('aria-label',t(e.dataset.a)));\n"
  "  $('de').setAttribute('aria-pressed',L==='de');$('en').setAttribute('aria-pressed',L==='en')}\n"
  "let set={flach:false,faktor:1,up:false,ut:false};\n"
  "try{Object.assign(set,JSON.parse(localStorage.getItem('rig')||'{}'))}catch(e){}\n"
  "let laeuft=false,gier=0,nick=0,gier0=0,nick0=0,roh=null,mitteOk=false,seit=0,letzte=0,nr=0,fehler=0,wach=null;\n"
  "const sitzung=1+Math.floor(Math.random()*4e9);\n"
  "\n"
  "// Blickrichtung im Raum: Rueckkamera (aufrecht) oder Oberkante (flach)\n"
  "function richtung(a,b,g,flach){\n"
  "  const ca=Math.cos(a*D),sa=Math.sin(a*D),cb=Math.cos(b*D),sb=Math.sin(b*D),cg=Math.cos(g*D),sg=Math.sin(g*D);\n"
  "  return flach?[-cb*sa,ca*cb,sb]:[-(ca*sg+sa*sb*cg),-(sa*sg-ca*sb*cg),-cb*cg];\n"
  "}\n"
  "const halb=x=>{x=(x+180)%360;return (x<0?x+360:x)-180};\n"
  "function lage(e){\n"
  "  if(!laeuft||e.alpha==null||e.beta==null||e.gamma==null)return;\n"
  "  const [x,y,z]=richtung(e.alpha,e.beta,e.gamma,set.flach),eben=Math.hypot(x,y);\n"
  "  nick=Math.atan2(z,eben)/D;\n"
  "  if(eben>.2){const r=Math.atan2(y,x)/D;if(roh!==null)gier+=halb(r-roh);roh=r}\n"
  "  letzte=performance.now();if(!seit)seit=letzte;\n"
  "  if(!mitteOk&&roh!==null&&letzte-seit>400)mitte();\n"
  "}\n"
  "function mitte(){gier0=gier;nick0=nick;mitteOk=true}\n"
  "const grenz=(x,a,b)=>Math.min(b,Math.max(a,x));\n"
  "function ziel(){return[grenz((gier-gier0)*set.faktor*(set.up?-1:1),-180,180),grenz((nick-nick0)*set.faktor*(set.ut?-1:1),-90,90)]}\n"
  "function status(k,art,mehr){meld=[k,art||'',mehr||''];$('status').textContent=t(k)+meld[2];$('status').className=meld[1]}\n"
  "function text(k){hin=k;$('text').textContent=t(k)}\n"
  "function neu(l){sprache(l);status(...meld);text(hin);$('start').textContent=t(laeuft?'stop':'start');zeigen()}\n"
  "\n"
  "// Immer nur eine Anfrage unterwegs: so stauen sich keine alten Lagen\n"
  "async function senden(){\n"
  "  while(laeuft){\n"
  "    const j=performance.now();\n"
  "    if(mitteOk&&j-letzte<400&&!document.hidden){\n"
  "      const [p,n]=ziel(),ab=new AbortController(),uhr=setTimeout(()=>ab.abort(),1500);\n"
  "      try{\n"
  "        const r=await fetch('/w',{method:'POST',body:[sitzung,++nr,Math.round(p*100),Math.round(n*100)].join(','),signal:ab.signal,cache:'no-store'});\n"
  "        if(!r.ok)throw 0;\n"
  "        fehler=0;if(laeuft)status('ok','ok',', '+Math.round(performance.now()-j)+' ms');\n"
  "      }catch(e){if(++fehler>1&&laeuft)status('weg','bad')}\n"
  "      clearTimeout(uhr);\n"
  "    }else if(j-letzte>1500)status('keine','bad');\n"
  "    await new Promise(f=>setTimeout(f,Math.max(fehler?150:1,20-(performance.now()-j))));\n"
  "  }\n"
  "}\n"
  "async function wachbleiben(){try{wach=await navigator.wakeLock.request('screen')}catch(e){}}\n"
  "async function start(){\n"
  "  if(laeuft){laeuft=false;$('start').textContent=t('start');$('mitte').disabled=true;status('halt');\n"
  "    text('t1');try{wach&&wach.release()}catch(e){}return}\n"
  "  try{\n"
  "    if(typeof DeviceOrientationEvent==='undefined')throw 0;\n"
  "    if(DeviceOrientationEvent.requestPermission&&await DeviceOrientationEvent.requestPermission()!=='granted')throw 0;\n"
  "  }catch(e){status('nein','bad');\n"
  "    text('t2');return}\n"
  "  laeuft=true;mitteOk=false;seit=0;roh=null;letzte=performance.now();fehler=0;\n"
  "  $('start').textContent=t('stop');$('mitte').disabled=false;status('verb');zeigen();wachbleiben();senden();\n"
  "}\n"
  "function zeigen(){\n"
  "  $('auf').setAttribute('aria-pressed',!set.flach);$('flach').setAttribute('aria-pressed',set.flach);\n"
  "  $('up').setAttribute('aria-pressed',set.up);$('ut').setAttribute('aria-pressed',set.ut);\n"
  "  $('faktor').value=set.faktor;$('wf').textContent=(L==='de'?set.faktor.toFixed(1).replace('.',','):set.faktor.toFixed(1))+'×';\n"
  "  if(laeuft)text(set.flach?'tf':'ta');\n"
  "  try{localStorage.setItem('rig',JSON.stringify(set))}catch(e){}\n"
  "}\n"
  "function bild(){\n"
  "  const [p,n]=mitteOk?ziel():[0,0],x=grenz(p,-80,80),y=grenz(n,-40,55);\n"
  "  $('wp').textContent=Math.round(x)+'°';$('wt').textContent=Math.round(y)+'°';\n"
  "  $('punkt').style.left=(50-x/1.6)+'%';$('punkt').style.top=((55-y)/.95)+'%';requestAnimationFrame(bild);\n"
  "}\n"
  "const haltung=f=>()=>{set.flach=f;mitteOk=false;seit=0;roh=null;zeigen()};\n"
  "$('start').onclick=start;$('mitte').onclick=mitte;$('auf').onclick=haltung(false);$('flach').onclick=haltung(true);\n"
  "$('up').onclick=()=>{set.up=!set.up;zeigen()};$('ut').onclick=()=>{set.ut=!set.ut;zeigen()};\n"
  "$('faktor').oninput=e=>{set.faktor=+e.target.value;zeigen()};\n"
  "addEventListener('deviceorientation',lage);\n"
  "document.addEventListener('visibilitychange',()=>{if(!document.hidden&&laeuft)wachbleiben()});\n"
  "$('de').onclick=()=>neu('de');$('en').onclick=()=>neu('en');\n"
  "neu();bild();\n"
  "</script></body></html>\n";

portMUX_TYPE sperre = portMUX_INITIALIZER_UNLOCKED;
uint32_t sitzung = 0, nummer = 0, empfangenMs = 0;
float zielPan = 0, zielTilt = 0;
bool jeEmpfangen = false;
uint32_t letzterSchrittMs = 0;

// "session,number,pan,tilt", Winkel in 1/100 Grad / angles in 1/100 degree
bool winkelUebernehmen(const char *text) {
  unsigned long s, n;
  int p, t;
  if (sscanf(text, "%lu,%lu,%d,%d", &s, &n, &p, &t) != 4) return false;
  if (p < -18000 || p > 18000 || t < -9000 || t > 9000) return false;
  portENTER_CRITICAL(&sperre);
  if (!jeEmpfangen || s != sitzung || n > nummer) {   // zu spaet, ignore late values
    sitzung = s;
    nummer = n;
    zielPan = p / 100.0f;
    zielTilt = t / 100.0f;
    empfangenMs = millis();
    jeEmpfangen = true;
  }
  portEXIT_CRITICAL(&sperre);
  return true;
}

esp_err_t seiteSenden(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, SEITE, sizeof(SEITE) - 1);
}

esp_err_t winkelEmpfangen(httpd_req_t *req) {
  char text[64];
  if (req->content_len == 0 || req->content_len >= sizeof(text)) return ESP_FAIL;
  size_t da = 0;
  while (da < req->content_len) {
    const int n = httpd_req_recv(req, text + da, req->content_len - da);
    if (n <= 0) return ESP_FAIL;
    da += n;
  }
  text[da] = 0;
  // In einem Stueck senden, das ist schneller / one packet keeps latency low
  static const char GUT[] = "HTTP/1.1 204 No Content\r\n\r\n";
  static const char SCHLECHT[] = "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n";
  const bool ok = winkelUebernehmen(text);
  const char *antwort = ok ? GUT : SCHLECHT;
  const int laenge = strlen(antwort);
  return httpd_send(req, antwort, laenge) == laenge ? ESP_OK : ESP_FAIL;
}

void stellen(const Achse &a) {
  const float us = constrain(a.mitteUs + a.grad * a.usProGrad, (float)US_MIN, (float)US_MAX);
  ledcWrite(a.pin, (uint32_t)lroundf(us * PWM_HZ * (1 << PWM_BITS) / 1e6f));
}

void bewegen(Achse &a, float ziel, float tempo, float dt) {
  ziel = constrain(ziel, a.minGrad, a.maxGrad);
  const float schritt = tempo * dt;
  a.grad += constrain(ziel - a.grad, -schritt, schritt);
  stellen(a);
}

void fehler(const char *text) {
  while (true) {                          // schnelles Blinken = Fehler / fast blinking = error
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
  conf.httpd.max_open_sockets = 3;        // jede braucht viel Speicher / each one needs a lot of memory
  conf.httpd.lru_purge_enable = true;
  if (httpd_ssl_start(&server, &conf) != ESP_OK) fehler("Webserver startet nicht / web server failed");

  httpd_uri_t seite = {};
  seite.uri = "/";
  seite.method = HTTP_GET;
  seite.handler = seiteSenden;
  httpd_register_uri_handler(server, &seite);
  httpd_uri_t winkel = {};
  winkel.uri = "/w";
  winkel.method = HTTP_POST;
  winkel.handler = winkelEmpfangen;
  httpd_register_uri_handler(server, &winkel);
}

void setup() {
  Serial.begin(115200);
  rgbLedWrite(PIN_LED, 0, 0, 0);

  if (!ledcAttach(pan.pin, PWM_HZ, PWM_BITS) || !ledcAttach(tilt.pin, PWM_HZ, PWM_BITS))
    fehler("Servo-Ausgang startet nicht / servo output failed");
  stellen(pan);
  delay(300);                             // nacheinander / one by one, easier on the supply
  stellen(tilt);

  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP(WLAN_NAME, WLAN_PASSWORT, WLAN_KANAL, 0, 2)) fehler("WLAN startet nicht / Wi-Fi failed");
  WiFi.setSleep(false);
  // DE: Bricht das WLAN schon aus der Naehe ab, hilft das bei manchen Modulen:
  // EN: If Wi-Fi drops even at close range, this helps with some boards:
  // WiFi.setTxPower(WIFI_POWER_8_5dBm);
  serverStarten();

  letzterSchrittMs = millis();
  Serial.println("Bereit / ready: WLAN verbinden / join the Wi-Fi, https://192.168.4.1");
}

void loop() {
  const uint32_t jetzt = millis();
  if (jetzt - letzterSchrittMs < 10) { delay(1); return; }
  const float dt = min((jetzt - letzterSchrittMs) / 1000.0f, 0.05f);
  letzterSchrittMs = jetzt;

  portENTER_CRITICAL(&sperre);
  const float p = zielPan, t = zielTilt;
  const bool verbunden = jeEmpfangen && millis() - empfangenMs < FUNK_TIMEOUT_MS;
  portEXIT_CRITICAL(&sperre);

  if (verbunden) {
    bewegen(pan, p, TEMPO_NORMAL, dt);
    bewegen(tilt, t, TEMPO_NORMAL, dt);
  } else {                                // kein Funk: zur Mitte / no signal: back to center
    bewegen(pan, 0, TEMPO_ZUR_MITTE, dt);
    bewegen(tilt, 0, TEMPO_ZUR_MITTE, dt);
  }
  static bool ledAn = false;
  if (verbunden != ledAn) {
    ledAn = verbunden;
    rgbLedWrite(PIN_LED, 0, ledAn ? 20 : 0, 0);
  }

  static uint32_t letzteAusgabe = 0;
  if (jetzt - letzteAusgabe > 1000) {
    letzteAusgabe = jetzt;
    Serial.printf("%s  Pan %.1f  Tilt %.1f  Heap %u\n",
                  verbunden ? "Verbunden/connected" : "Warte/waiting      ", pan.grad, tilt.grad, (unsigned)ESP.getFreeHeap());
  }
}
