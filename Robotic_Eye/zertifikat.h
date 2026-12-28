// DE: Erzeugt beim ersten Start ein eigenes HTTPS-Zertifikat und merkt es sich.
//     So hat jedes Geraet seinen eigenen geheimen Schluessel.
// EN: Creates its own HTTPS certificate on first start and stores it.
//     That way every device has its own secret key.
#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <esp_random.h>
#include <mbedtls/asn1write.h>
#include <mbedtls/ecp.h>
#include <mbedtls/oid.h>
#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>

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
