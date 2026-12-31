#pragma once
#include <WiFi.h>
constexpr uint32_t BR_TLS12 = 0x0303;
namespace BearSSL {
struct X509List {
  explicit X509List(const char *) {}
  size_t getCount() const { return 1; }
};
struct WiFiClientSecure : public WiFiClient {
  bool insecure = false;
  void setInsecure() { insecure = true; }
  bool verified = false, tls12 = false, allowTLS = true;
  bool setSSLVersion(uint32_t minimum, uint32_t maximum) {
    tls12 = minimum == BR_TLS12 && maximum == BR_TLS12;
    return tls12 && allowTLS;
  }
  void setTrustAnchors(X509List *anchor) { verified = anchor != nullptr; }
  void setBufferSizes(unsigned, unsigned) {}
};
}
