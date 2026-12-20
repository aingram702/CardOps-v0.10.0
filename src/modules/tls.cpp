// =============================================================================
//  tls.cpp - TLS certificate grabber (mbedtls). Connects to a host:443, does a
//  handshake (no verification), and records the peer certificate details +
//  negotiated protocol/cipher. Inventory + expiry/weak-proto findings.
//
//  *** BUILD NOTE ***  Uses the bundled mbedtls directly (the Arduino
//  WiFiClientSecure doesn't expose the peer cert). API names are mbedtls-
//  version-sensitive; if it won't build, set -DCARDOPS_WITH_TLS=0 (stub).
// =============================================================================
#include "../config.h"

#if CARDOPS_WITH_TLS

#include "modules.h"
#include "../ui.h"
#include "../sdlog.h"
#include "../rtcclock.h"
#include "../session.h"
#include "../netid.h"
#include <WiFi.h>
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/x509_crt.h"

namespace mod {

static bool tlsJoin() {
  if (WiFi.status() == WL_CONNECTED) return true;
  String ssid = ui::textInput("SSID");
  if (ssid.isEmpty()) return false;
  String pass = ui::textInput("Password", "", true);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(netid::hostname());
  WiFi.begin(ssid.c_str(), pass.length() ? pass.c_str() : nullptr);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) delay(200);
  if (WiFi.status() == WL_CONNECTED) { if (!clk::isSet()) clk::syncNtp(); return true; }
  return false;
}

void tlsGrab() {
  if (!tlsJoin()) { ui::toast("not connected", 1000); return; }
  String host = ui::textInput("TLS host", "");
  if (host.isEmpty()) return;
  String port = ui::textInput("Port", "443");
  if (port.isEmpty()) port = "443";

  ui::LogPane pane("TLS cert");
  pane.push(host + ":" + port);

  mbedtls_net_context fd; mbedtls_ssl_context ssl; mbedtls_ssl_config conf;
  mbedtls_ctr_drbg_context ctr; mbedtls_entropy_context ent;
  mbedtls_net_init(&fd); mbedtls_ssl_init(&ssl); mbedtls_ssl_config_init(&conf);
  mbedtls_ctr_drbg_init(&ctr); mbedtls_entropy_init(&ent);

  String path = sdlog::uniquePath("tls", "txt");
  const char* pers = "cardops";
  bool ok = false;
  do {
    if (mbedtls_ctr_drbg_seed(&ctr, mbedtls_entropy_func, &ent,
                              (const unsigned char*)pers, strlen(pers)) != 0) { pane.push("rng fail"); break; }
    if (mbedtls_net_connect(&fd, host.c_str(), port.c_str(), MBEDTLS_NET_PROTO_TCP) != 0) { pane.push("connect fail"); break; }
    if (mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
                                    MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT) != 0) { pane.push("conf fail"); break; }
    mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_NONE);
    mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &ctr);
    if (mbedtls_ssl_setup(&ssl, &conf) != 0) { pane.push("setup fail"); break; }
    mbedtls_ssl_set_hostname(&ssl, host.c_str());
    mbedtls_ssl_set_bio(&ssl, &fd, mbedtls_net_send, mbedtls_net_recv, NULL);

    int ret;
    while ((ret = mbedtls_ssl_handshake(&ssl)) != 0)
      if (ret != MBEDTLS_ERR_SSL_WANT_READ && ret != MBEDTLS_ERR_SSL_WANT_WRITE) break;
    if (ret != 0) { pane.push("handshake err"); break; }

    String proto = mbedtls_ssl_get_version(&ssl);
    String cipher = mbedtls_ssl_get_ciphersuite(&ssl);
    sdlog::appendLine(path, "host=" + host + ":" + port);
    sdlog::appendLine(path, "when=" + clk::stamp());
    sdlog::appendLine(path, "proto=" + proto);
    sdlog::appendLine(path, "cipher=" + cipher);
    pane.push(proto + " " + cipher.substring(0, 20));

    const mbedtls_x509_crt* cert = mbedtls_ssl_get_peer_cert(&ssl);
    if (cert) {
      char buf[2048];
      int n = mbedtls_x509_crt_info(buf, sizeof(buf) - 1, "  ", cert);
      if (n > 0) {
        buf[n] = 0;
        // write the whole info block; surface subject + validity lines on screen
        String info(buf);
        int start = 0;
        while (start < (int)info.length()) {
          int nl = info.indexOf('\n', start);
          String line = info.substring(start, nl < 0 ? info.length() : nl);
          line.trim();
          if (line.length()) {
            sdlog::appendLine(path, line);
            if (line.startsWith("subject name") || line.startsWith("issuer name") ||
                line.startsWith("expires on") || line.startsWith("issued on"))
              pane.push(line.substring(0, 38));
          }
          if (nl < 0) break; start = nl + 1;
        }
      }
    } else pane.push("no peer cert");
    session::bump("tls_certs");
    ok = true;
  } while (0);

  mbedtls_ssl_close_notify(&ssl);
  mbedtls_net_free(&fd);
  mbedtls_ssl_free(&ssl);
  mbedtls_ssl_config_free(&conf);
  mbedtls_ctr_drbg_free(&ctr);
  mbedtls_entropy_free(&ent);

  pane.push(ok ? "-> tls.txt" : "failed");
  pane.status("`=back");
  while (!pane.pumpExit()) delay(20);
}

}  // namespace mod

#else
#include "modules.h"
#include "../ui.h"
namespace mod { void tlsGrab() { ui::toast("TLS disabled in build", 1000); } }
#endif  // CARDOPS_WITH_TLS
