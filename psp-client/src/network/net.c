#include "net.h"

#include <curl/curl.h>
#include <pspkernel.h>
#include <pspnet.h>
#include <pspnet_apctl.h>
#include <pspnet_inet.h>
#include <pspnet_resolver.h>
#include <psputility_netmodules.h>
#include <pspwlan.h>

#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#define URL_CAP 2048u
#define DEST_CAP 1024u
#define TOKEN_CAP 1024u
#define JSON_CAP (64u * 1024u)
#define API_BUDGET_US 12000000LL
#define DOWNLOAD_BUDGET_US 90000000LL
#define CONNECT_BUDGET_US 20000000LL
#define CA_FILE "assets/cacert.pem"

static int initialized, common_loaded, inet_loaded;
static int net_started, inet_started, resolver_started, apctl_started;
static int curl_started, connected_profile;
static int cancel_flag;
static char last_error[192];

struct transfer {
  char *out;
  size_t cap, used, limit;
  FILE *file;
  int download, failure;
  long status;
  SceInt64 deadline;
};

static int cancelled(void) { return __atomic_load_n(&cancel_flag, __ATOMIC_RELAXED); }

void net_cancel(void) { __atomic_store_n(&cancel_flag, 1, __ATOMIC_RELAXED); }

void net_clear_cancel(void) { __atomic_store_n(&cancel_flag, 0, __ATOMIC_RELAXED); }

static int errorf(int code, const char *format, ...) {
  va_list args;
  va_start(args, format);
  vsnprintf(last_error, sizeof(last_error), format, args);
  va_end(args);
  return code;
}

const char *net_error(void) { return last_error; }

/* Only undo successful steps owned by this module, in reverse order. */
static void cleanup(void) {
  if (curl_started) {
    curl_global_cleanup();
    curl_started = 0;
  }
  if (apctl_started) {
    sceNetApctlDisconnect();
    sceNetApctlTerm();
    apctl_started = 0;
  }
  if (resolver_started) {
    sceNetResolverTerm();
    resolver_started = 0;
  }
  if (inet_started) {
    sceNetInetTerm();
    inet_started = 0;
  }
  if (net_started) {
    sceNetTerm();
    net_started = 0;
  }
  if (inet_loaded) {
    sceUtilityUnloadNetModule(PSP_NET_MODULE_INET);
    inet_loaded = 0;
  }
  if (common_loaded) {
    sceUtilityUnloadNetModule(PSP_NET_MODULE_COMMON);
    common_loaded = 0;
  }
  initialized = 0;
  connected_profile = 0;
}

int net_init(void) {
  int result;
  CURLcode cc;
  if (initialized) {
    last_error[0] = '\0';
    return 0;
  }
#define INIT_STEP(call, flag, name)                                                                \
  do {                                                                                             \
    result = (call);                                                                               \
    if (result < 0) {                                                                              \
      errorf(-1, name " failed (PSP 0x%08lx)", (unsigned long)(unsigned int)result);               \
      cleanup();                                                                                   \
      return -1;                                                                                   \
    }                                                                                              \
    (flag) = 1;                                                                                    \
  } while (0)
  INIT_STEP(sceUtilityLoadNetModule(PSP_NET_MODULE_COMMON), common_loaded,
            "Load COMMON network module");
  INIT_STEP(sceUtilityLoadNetModule(PSP_NET_MODULE_INET), inet_loaded, "Load INET network module");
  INIT_STEP(sceNetInit(128 * 1024, 0x30, 4096, 0x30, 4096), net_started,
            "Network pool initialization");
  INIT_STEP(sceNetInetInit(), inet_started, "Inet initialization");
  INIT_STEP(sceNetResolverInit(), resolver_started, "Resolver initialization");
  INIT_STEP(sceNetApctlInit(0x8000, 0x30), apctl_started, "APCTL initialization");
#undef INIT_STEP
  cc = curl_global_init(CURL_GLOBAL_DEFAULT);
  if (cc != CURLE_OK) {
    errorf(-1, "curl initialization failed: %s", curl_easy_strerror(cc));
    cleanup();
    return -1;
  }
  curl_started = 1;
  initialized = 1;
  last_error[0] = '\0';
  return 0;
}

int net_connected(void) {
  int state;
  return initialized && sceWlanGetSwitchState() > 0 && sceNetApctlGetState(&state) >= 0 &&
         state == PSP_NET_APCTL_STATE_GOT_IP;
}

static int connection_check(SceInt64 deadline) {
  if (cancelled())
    return errorf(-1, "Connection cancelled");
  if (sceWlanGetSwitchState() <= 0)
    return errorf(-1, "WLAN switch is off; enable it on the PSP");
  if (sceKernelGetSystemTimeWide() >= deadline)
    return errorf(-1, "Wi-Fi connection timed out after 20 seconds");
  return 0;
}

int net_connect(int profile) {
  int state, rc;
  SceInt64 deadline;
  last_error[0] = '\0';
  if (profile < 1 || profile > 10)
    return errorf(-1, "Choose an existing XMB Wi-Fi profile from 1 to 10");
  if (!initialized)
    return errorf(-1, "Network is not initialized");
  deadline = sceKernelGetSystemTimeWide() + CONNECT_BUDGET_US;
  if (connection_check(deadline) < 0)
    return -1;
  rc = sceNetApctlGetState(&state);
  if (rc < 0)
    return errorf(-1, "Cannot read Wi-Fi state (PSP 0x%08lx)", (unsigned long)(unsigned int)rc);
  if (state == PSP_NET_APCTL_STATE_GOT_IP && connected_profile == profile)
    return 0;
  /* Do not connect twice while APCTL is active, including a profile change. */
  if (state != PSP_NET_APCTL_STATE_DISCONNECTED) {
    rc = sceNetApctlDisconnect();
    if (rc < 0)
      return errorf(-1, "Cannot disconnect the previous Wi-Fi profile");
    do {
      if (connection_check(deadline) < 0)
        goto fail;
      rc = sceNetApctlGetState(&state);
      if (rc < 0) {
        errorf(-1, "Cannot read Wi-Fi state");
        goto fail;
      }
      if (state != PSP_NET_APCTL_STATE_DISCONNECTED)
        sceKernelDelayThread(100000);
    } while (state != PSP_NET_APCTL_STATE_DISCONNECTED);
  }
  connected_profile = 0;
  if (connection_check(deadline) < 0)
    goto fail;
  rc = sceNetApctlConnect(profile);
  if (rc < 0) {
    errorf(-1, "Cannot connect XMB profile %d (PSP 0x%08lx)", profile,
           (unsigned long)(unsigned int)rc);
    goto fail;
  }
  for (;;) {
    if (connection_check(deadline) < 0)
      goto fail;
    rc = sceNetApctlGetState(&state);
    if (rc < 0) {
      errorf(-1, "Cannot read Wi-Fi state");
      goto fail;
    }
    if (state == PSP_NET_APCTL_STATE_GOT_IP) {
      connected_profile = profile;
      return 0;
    }
    sceKernelDelayThread(100000);
  }
fail:
  sceNetApctlDisconnect();
  connected_profile = 0;
  return -1;
}

void net_shutdown(void) {
  net_cancel();
  cleanup();
}

static int hex_value(unsigned char c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  return -1;
}

static int ascii_alnum(unsigned char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

/* Conservative RFC3986 subset. Escaped path separators/dots/percent signs
 * are rejected as well, so a server cannot turn an accepted path into '..'. */
static int valid_relative(const char *s, size_t n, int allow_query) {
  size_t i, segment = 0;
  int query = 0;
  if (n >= 2 && s[0] == '/' && s[1] == '/')
    return 0;
  for (i = 0; i < n; ++i) {
    unsigned char c = (unsigned char)s[i];
    if (c == '?') {
      if (!allow_query)
        return 0;
      if (!query) {
        size_t len = i - segment;
        if ((len == 1 && s[segment] == '.') ||
            (len == 2 && s[segment] == '.' && s[segment + 1] == '.'))
          return 0;
        query = 1;
      }
      continue;
    }
    if (c == '%') {
      int a, b, decoded;
      if (i + 2 >= n)
        return 0;
      a = hex_value((unsigned char)s[i + 1]);
      b = hex_value((unsigned char)s[i + 2]);
      if (a < 0 || b < 0)
        return 0;
      decoded = a * 16 + b;
      if (decoded < 32 || decoded == 127 || decoded == '\\')
        return 0;
      if (!query && (decoded == '/' || decoded == '.' || decoded == '%' || decoded == ':' ||
                     decoded == '?' || decoded == '#'))
        return 0;
      i += 2;
      continue;
    }
    if (c < 33 || c >= 127 || c == '\\' || c == '#')
      return 0;
    if (!ascii_alnum(c) && !strchr("-._~!$&'()*+,;=:@/[]", c))
      return 0;
    if (!query && c == ':')
      return 0;
    if (!query && c == '/') {
      size_t len = i - segment;
      if ((i > 0 && s[i - 1] == '/') || (len == 1 && s[segment] == '.') ||
          (len == 2 && s[segment] == '.' && s[segment + 1] == '.'))
        return 0;
      segment = i + 1;
    }
  }
  if (!query) {
    size_t len = n - segment;
    if ((len == 1 && s[segment] == '.') || (len == 2 && s[segment] == '.' && s[segment + 1] == '.'))
      return 0;
  }
  return 1;
}

static int build_url(const char *base, const char *path, char url[URL_CAP]) {
  size_t bn, pn, authority_end, host_end, i, label;
  unsigned int port = 0;
  if (!base || !path)
    return 0;
  bn = strnlen(base, URL_CAP);
  pn = strnlen(path, URL_CAP);
  if (bn == URL_CAP || pn == URL_CAP || bn < 9 || strncmp(base, "https://", 8) != 0)
    return 0;
  authority_end = 8;
  while (authority_end < bn && base[authority_end] != '/')
    ++authority_end;
  host_end = 8;
  while (host_end < authority_end && base[host_end] != ':')
    ++host_end;
  if (host_end == 8 || host_end - 8 > 253)
    return 0;
  label = 8;
  for (i = 8; i <= host_end; ++i) {
    if (i == host_end || base[i] == '.') {
      size_t len = i - label;
      if (len == 0 || len > 63 || base[label] == '-' || base[i - 1] == '-')
        return 0;
      label = i + 1;
    } else if (!ascii_alnum((unsigned char)base[i]) && base[i] != '-') {
      return 0;
    }
  }
  if (host_end < authority_end) {
    if (host_end + 1 == authority_end)
      return 0;
    for (i = host_end + 1; i < authority_end; ++i) {
      if (base[i] < '0' || base[i] > '9')
        return 0;
      unsigned int digit = (unsigned int)(base[i] - '0');
      if (port > (65535u - digit) / 10u)
        return 0;
      port = port * 10u + digit;
    }
    if (port == 0)
      return 0;
  }
  if (!valid_relative(base + authority_end, bn - authority_end, 0) || !valid_relative(path, pn, 1))
    return 0;
  /* A leading single slash is relative to the base's optional path prefix. */
  if (bn > authority_end && base[bn - 1] == '/')
    --bn;
  if (pn > 0 && path[0] == '/') {
    ++path;
    --pn;
  }
  if (bn + 1 + pn >= URL_CAP)
    return 0;
  memcpy(url, base, bn);
  url[bn] = '/';
  memcpy(url + bn + 1, path, pn);
  url[bn + 1 + pn] = '\0';
  return 1;
}

static int valid_bearer(const char *token) {
  size_t i, n;
  if (!token || !token[0])
    return 1;
  n = strnlen(token, TOKEN_CAP + 1u);
  if (n > TOKEN_CAP)
    return 0;
  for (i = 0; i < n; ++i)
    if (!ascii_alnum((unsigned char)token[i]) && !strchr("-._~+/=", token[i]))
      return 0;
  return 1;
}

/* Include base path prefixes, optional trailing slash and escaped letters. */
static int qr_status_url(const char *url) {
  static const char suffix[] = "/auth/qr/status";
  char decoded[URL_CAP];
  const char *p = strchr(url + 8, '/');
  size_t n = 0;
  if (!p)
    return 0;
  while (*p && *p != '?' && n + 1 < sizeof(decoded)) {
    if (*p == '%') {
      decoded[n++] = (char)(hex_value((unsigned char)p[1]) * 16 + hex_value((unsigned char)p[2]));
      p += 3;
    } else
      decoded[n++] = *p++;
  }
  while (n && decoded[n - 1] == '/')
    --n;
  return n >= sizeof(suffix) - 1 &&
         strncasecmp(decoded + n - (sizeof(suffix) - 1), suffix, sizeof(suffix) - 1) == 0;
}

static int retryable(CURLcode code) {
  switch (code) {
  case CURLE_COULDNT_RESOLVE_HOST:
  case CURLE_COULDNT_CONNECT:
  case CURLE_SEND_ERROR:
  case CURLE_RECV_ERROR:
  case CURLE_GOT_NOTHING:
  case CURLE_OPERATION_TIMEDOUT:
  case CURLE_PARTIAL_FILE:
    return 1;
  default:
    return 0;
  }
}

static int progress_cb(void *opaque, curl_off_t total, curl_off_t now, curl_off_t upload_total,
                       curl_off_t uploaded) {
  struct transfer *t = opaque;
  (void)upload_total;
  (void)uploaded;
  if (cancelled()) {
    t->failure = NET_ERR_CANCELLED;
    return 1;
  }
  if (sceKernelGetSystemTimeWide() >= t->deadline) {
    t->failure = NET_ERR_TIMEOUT;
    return 1;
  }
  if (total > 0 && (uint64_t)total > t->limit) {
    t->failure = NET_ERR_TOO_LARGE;
    return 1;
  }
  if (now > 0 && (uint64_t)now > t->limit) {
    t->failure = NET_ERR_TOO_LARGE;
    return 1;
  }
  return 0;
}

static size_t write_cb(char *ptr, size_t size, size_t count, void *opaque) {
  struct transfer *t = opaque;
  size_t n;
  if (size && count > SIZE_MAX / size) {
    t->failure = NET_ERR_TOO_LARGE;
    return 0;
  }
  n = size * count;
  if (cancelled()) {
    t->failure = NET_ERR_CANCELLED;
    return 0;
  }
  if (t->failure)
    return 0;
  if (n > t->limit - t->used) {
    t->failure = NET_ERR_TOO_LARGE;
    return 0;
  }
  if (t->download) {
    if (t->status != 200) {
      t->failure = NET_ERR_HTTP;
      return 0;
    }
    if (n && fwrite(ptr, 1, n, t->file) != n) {
      t->failure = NET_ERR_IO;
      return 0;
    }
  } else {
    memcpy(t->out + t->used, ptr, n);
    t->out[t->used + n] = '\0';
  }
  t->used += n;
  return n;
}

static int header_name(const char *s, size_t n, const char *name) {
  size_t len = strlen(name);
  return n >= len && strncasecmp(s, name, len) == 0;
}

static size_t header_cb(char *ptr, size_t size, size_t count, void *opaque) {
  struct transfer *t = opaque;
  size_t n, i;
  if (size && count > SIZE_MAX / size)
    return 0;
  n = size * count;
  if (cancelled()) {
    t->failure = NET_ERR_CANCELLED;
    return 0;
  }
  if (n >= 5 && memcmp(ptr, "HTTP/", 5) == 0) {
    for (i = 5; i < n && ptr[i] != ' '; ++i) {
    }
    if (i + 3 < n && ptr[i + 1] >= '1' && ptr[i + 1] <= '5' && ptr[i + 2] >= '0' &&
        ptr[i + 2] <= '9' && ptr[i + 3] >= '0' && ptr[i + 3] <= '9')
      t->status = (ptr[i + 1] - '0') * 100 + (ptr[i + 2] - '0') * 10 + ptr[i + 3] - '0';
  }
  if (header_name(ptr, n, "Content-Encoding:")) {
    size_t start = strlen("Content-Encoding:"), end = n;
    while (start < end && (ptr[start] == ' ' || ptr[start] == '\t'))
      ++start;
    while (end > start && (ptr[end - 1] == '\r' || ptr[end - 1] == '\n' || ptr[end - 1] == ' ' ||
                           ptr[end - 1] == '\t'))
      --end;
    if (end - start != 8 || strncasecmp(ptr + start, "identity", 8) != 0) {
      t->failure = NET_ERR_ENCODING;
      return 0;
    }
  }
  /* No Range request is sent. Even unsolicited 206 / Content-Range fails. */
  if (t->download && header_name(ptr, n, "Content-Range:")) {
    t->failure = NET_ERR_HTTP;
    return 0;
  }
  if (t->download && n == 2 && ptr[0] == '\r' && ptr[1] == '\n' && t->status >= 200 &&
      t->status != 200) {
    t->failure = NET_ERR_HTTP;
    return 0;
  }
  return n;
}

static CURLcode configure(CURL *easy, const char *url, struct transfer *t) {
  CURLcode cc;
  SceInt64 remaining = t->deadline - sceKernelGetSystemTimeWide();
  long timeout_ms;
  if (remaining <= 0) {
    t->failure = NET_ERR_TIMEOUT;
    return CURLE_OPERATION_TIMEDOUT;
  }
  timeout_ms = (long)((remaining + 999) / 1000);
#define SET(option, value)                                                                         \
  do {                                                                                             \
    cc = curl_easy_setopt(easy, (option), (value));                                                \
    if (cc != CURLE_OK)                                                                            \
      return cc;                                                                                   \
  } while (0)
  SET(CURLOPT_URL, url);
  SET(CURLOPT_PROTOCOLS, (long)CURLPROTO_HTTPS);
  SET(CURLOPT_REDIR_PROTOCOLS, (long)CURLPROTO_HTTPS);
  SET(CURLOPT_FOLLOWLOCATION, 0L);
  SET(CURLOPT_MAXREDIRS, 0L);
  SET(CURLOPT_PROXY, ""); /* Never inherit an environment HTTP proxy. */
  SET(CURLOPT_NETRC, (long)CURL_NETRC_IGNORED);
  SET(CURLOPT_SSL_VERIFYPEER, 1L);
  SET(CURLOPT_SSL_VERIFYHOST, 2L);
  SET(CURLOPT_CAINFO, CA_FILE);
  SET(CURLOPT_SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2);
  SET(CURLOPT_HTTP_VERSION, (long)CURL_HTTP_VERSION_1_1);
  SET(CURLOPT_NOSIGNAL, 1L);
  SET(CURLOPT_CONNECTTIMEOUT_MS, timeout_ms < 5000 ? timeout_ms : 5000L);
  SET(CURLOPT_TIMEOUT_MS, timeout_ms);
  SET(CURLOPT_TCP_KEEPALIVE, 1L);
  SET(CURLOPT_BUFFERSIZE, t->download ? 16384L : 4096L);
  SET(CURLOPT_ACCEPT_ENCODING, "identity");
  SET(CURLOPT_HTTP_CONTENT_DECODING, 0L);
  SET(CURLOPT_FAILONERROR, 0L); /* API HTTP errors retain their bounded body. */
  SET(CURLOPT_WRITEFUNCTION, write_cb);
  SET(CURLOPT_WRITEDATA, t);
  SET(CURLOPT_HEADERFUNCTION, header_cb);
  SET(CURLOPT_HEADERDATA, t);
  SET(CURLOPT_NOPROGRESS, 0L);
  SET(CURLOPT_XFERINFOFUNCTION, progress_cb);
  SET(CURLOPT_XFERINFODATA, t);
  if (t->limit > 0)
    SET(CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)t->limit);
#undef SET
  return CURLE_OK;
}

static const char *http_reason(long status) {
  switch (status) {
  case 200:
    return "OK";
  case 201:
    return "Created";
  case 202:
    return "Accepted";
  case 204:
    return "No Content";
  case 301:
  case 302:
  case 303:
  case 307:
  case 308:
    return "Redirect refused";
  case 400:
    return "Bad Request";
  case 401:
    return "Unauthorized";
  case 403:
    return "Forbidden";
  case 404:
    return "Not Found";
  case 409:
    return "Conflict";
  case 410:
    return "Gone";
  case 413:
    return "Payload Too Large";
  case 422:
    return "Unprocessable Entity";
  case 429:
    return "Too Many Requests";
  case 500:
    return "Internal Server Error";
  case 502:
    return "Bad Gateway";
  case 503:
    return "Service Unavailable";
  case 504:
    return "Gateway Timeout";
  case 206:
    return "Partial response refused";
  default:
    return "Unexpected response";
  }
}

/* Never use curl's URL-bearing error buffer or copy server text/tokens here. */
static int transfer_error(CURLcode cc, const struct transfer *t) {
  int code = t->failure;
  if (cancelled() || code == NET_ERR_CANCELLED)
    return errorf(NET_ERR_CANCELLED, "Network operation cancelled");
  if (code == NET_ERR_TOO_LARGE || cc == CURLE_FILESIZE_EXCEEDED)
    return errorf(NET_ERR_TOO_LARGE, "Response exceeds the allowed byte limit");
  if (code == NET_ERR_IO)
    return errorf(code, "Cannot write the partial download");
  if (code == NET_ERR_HTTP)
    return errorf(code, "HTTP %ld %s; download requires a complete HTTP 200 response", t->status,
                  http_reason(t->status));
  if (code == NET_ERR_ENCODING)
    return errorf(code, "Server returned compressed content; identity encoding is required");
  if (code == NET_ERR_TIMEOUT || cc == CURLE_OPERATION_TIMEDOUT)
    return errorf(NET_ERR_TIMEOUT, "Network operation timed out");
  switch (cc) {
  case CURLE_PEER_FAILED_VERIFICATION:
  case CURLE_SSL_CACERT_BADFILE:
  case CURLE_SSL_CONNECT_ERROR:
  case CURLE_SSL_CERTPROBLEM:
  case CURLE_SSL_CIPHER:
    return errorf(NET_ERR_TLS, "TLS verification/handshake failed; check PSP "
                               "date/time, CA bundle and server compatibility");
  default:
    return errorf(NET_ERR_TRANSPORT, "HTTPS transfer failed: %s", curl_easy_strerror(cc));
  }
}

static int ready(void) {
  if (cancelled())
    return errorf(NET_ERR_CANCELLED, "Network operation cancelled");
  if (!initialized)
    return errorf(NET_ERR_INIT, "Network is not initialized");
  if (!net_connected())
    return errorf(NET_ERR_CONNECTION,
                  "Wi-Fi is not connected; check the WLAN switch and XMB profile");
  return 0;
}

int net_request(const char *base, const char *method, const char *path, const char *json_body,
                const char *bearer, char *out, size_t cap) {
  char url[URL_CAP], authorization[TOKEN_CAP + 24u];
  struct curl_slist *headers = NULL, *next;
  struct transfer t;
  CURL *easy;
  CURLcode cc;
  int attempt, rc, is_get, attempts;
  long status;
  size_t body_len = 0;
  SceInt64 deadline;
  last_error[0] = '\0';
  if (out && cap)
    out[0] = '\0';
  if (!out || !cap || !method ||
      (strcmp(method, "GET") && strcmp(method, "POST") && strcmp(method, "DELETE")) ||
      !build_url(base, path, url) || !valid_bearer(bearer))
    return errorf(NET_ERR_ARGUMENT, "Invalid request: use HTTPS, a safe relative path, "
                                    "GET/POST/DELETE and a valid output buffer/token");
  if (json_body)
    body_len = strnlen(json_body, JSON_CAP + 1u);
  is_get = strcmp(method, "GET") == 0;
  if (body_len > JSON_CAP || (is_get && body_len))
    return errorf(NET_ERR_ARGUMENT, "JSON body exceeds 64 KiB, or a GET body was supplied");
  rc = ready();
  if (rc < 0)
    return rc;
  deadline = sceKernelGetSystemTimeWide() + API_BUDGET_US;
  headers = curl_slist_append(NULL, "Content-Type: application/json");
  if (!headers)
    return errorf(NET_ERR_TRANSPORT, "Cannot allocate HTTP headers");
  next = curl_slist_append(headers, "Expect:");
  if (!next) {
    curl_slist_free_all(headers);
    return errorf(NET_ERR_TRANSPORT, "Cannot allocate HTTP headers");
  }
  headers = next;
  if (bearer && bearer[0]) {
    snprintf(authorization, sizeof(authorization), "Authorization: Bearer %s", bearer);
    next = curl_slist_append(headers, authorization);
    memset(authorization, 0, sizeof(authorization));
    if (!next) {
      curl_slist_free_all(headers);
      return errorf(NET_ERR_TRANSPORT, "Cannot allocate authorization header");
    }
    headers = next;
  }
  attempts = is_get && !qr_status_url(url) ? 2 : 1;
  rc = NET_ERR_TRANSPORT;
  for (attempt = 0; attempt < attempts; ++attempt) {
    memset(&t, 0, sizeof(t));
    t.out = out;
    t.cap = cap;
    t.limit = cap - 1;
    t.deadline = deadline;
    out[0] = '\0';
    rc = ready();
    if (rc < 0)
      break;
    easy = curl_easy_init();
    if (!easy) {
      rc = errorf(NET_ERR_TRANSPORT, "Cannot allocate curl request");
      break;
    }
    cc = configure(easy, url, &t);
    if (cc == CURLE_OK)
      cc = curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers);
    if (cc == CURLE_OK && !is_get) {
      cc = curl_easy_setopt(easy, CURLOPT_POSTFIELDS, json_body ? json_body : "");
      if (cc == CURLE_OK)
        cc = curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)body_len);
      if (cc == CURLE_OK)
        cc = curl_easy_setopt(easy, CURLOPT_CUSTOMREQUEST, method);
    }
    if (cc == CURLE_OK)
      cc = curl_easy_perform(easy);
    status = 0;
    curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(easy);
    if (cancelled())
      t.failure = NET_ERR_CANCELLED;
    if (cc == CURLE_OK && !t.failure && status >= 100 && status <= 599) {
      rc = (int)status;
      if (status < 200 || status >= 300)
        errorf(rc, "HTTP %ld %s; response body is in the caller buffer", status,
               http_reason(status));
      else
        last_error[0] = '\0';
      break;
    }
    if (cc == CURLE_OK && !t.failure) {
      rc = errorf(NET_ERR_HTTP, "Server returned no valid HTTP status");
      break;
    }
    rc = transfer_error(cc, &t);
    if (t.failure || !retryable(cc) || attempt + 1 == attempts || cancelled() ||
        sceKernelGetSystemTimeWide() >= deadline)
      break;
  }
  curl_slist_free_all(headers);
  return rc;
}

int net_download(const char *base, const char *path, const char *destination, size_t max_bytes) {
  char url[URL_CAP], partial[DEST_CAP + 6u];
  struct transfer t;
  CURL *easy;
  CURLcode cc;
  size_t dn;
  long status;
  int attempt, rc, close_failed;
  SceInt64 deadline;
  last_error[0] = '\0';
  dn = destination ? strnlen(destination, DEST_CAP) : 0;
  if (!build_url(base, path, url) || !dn || dn == DEST_CAP || destination[dn - 1] == '/' ||
      !max_bytes || max_bytes > NET_DOWNLOAD_MAX_BYTES)
    return errorf(NET_ERR_ARGUMENT, "Invalid download: use HTTPS, a safe relative path, a file "
                                    "destination and a limit of 1..16 MiB");
  rc = ready();
  if (rc < 0)
    return rc;
  snprintf(partial, sizeof(partial), "%s.part", destination);
  deadline = sceKernelGetSystemTimeWide() + DOWNLOAD_BUDGET_US;
  for (attempt = 0; attempt < 2; ++attempt) {
    memset(&t, 0, sizeof(t));
    t.download = 1;
    t.limit = max_bytes;
    t.deadline = deadline;
    rc = ready();
    if (rc < 0)
      return rc;
    if (sceKernelGetSystemTimeWide() >= deadline)
      return errorf(NET_ERR_TIMEOUT, "Download timed out");
    /* Restart from zero, never append or reuse an unverified partial file. */
    t.file = fopen(partial, "wb");
    if (!t.file)
      return errorf(NET_ERR_IO, "Cannot create the partial download file");
    easy = curl_easy_init();
    if (!easy) {
      fclose(t.file);
      remove(partial);
      return errorf(NET_ERR_TRANSPORT, "Cannot allocate curl download");
    }
    cc = configure(easy, url, &t);
    if (cc == CURLE_OK)
      cc = curl_easy_perform(easy);
    status = 0;
    curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &status);
    t.status = status;
    curl_easy_cleanup(easy);
    close_failed = fflush(t.file) != 0;
    if (!close_failed && cc == CURLE_OK && !t.failure && status == 200 && t.used > 0 &&
        !cancelled() && fsync(fileno(t.file)) != 0)
      close_failed = 1;
    if (fclose(t.file) != 0)
      close_failed = 1;
    t.file = NULL;
    if (cancelled())
      t.failure = NET_ERR_CANCELLED;
    if (!t.failure && sceKernelGetSystemTimeWide() >= deadline)
      t.failure = NET_ERR_TIMEOUT;
    if (!t.failure && close_failed)
      t.failure = NET_ERR_IO;
    if (cc == CURLE_OK && !t.failure && status == 200 && t.used > 0) {
      if (rename(partial, destination) != 0) {
        remove(partial);
        return errorf(NET_ERR_IO, "Cannot rename completed download; existing "
                                  "destination was not deliberately removed");
      }
      last_error[0] = '\0';
      return 0;
    }
    remove(partial);
    if (cc == CURLE_OK && !t.failure) {
      if (status != 200)
        t.failure = NET_ERR_HTTP;
      else
        return errorf(NET_ERR_HTTP, "Download was empty; destination unchanged");
    }
    rc = transfer_error(cc, &t);
    if (t.failure || !retryable(cc) || attempt != 0 || cancelled() ||
        sceKernelGetSystemTimeWide() >= deadline)
      return rc;
  }
  return rc;
}


#define BROWSER_BODY_MAX 8192u
#define BROWSER_RESPONSE_MAX (64u * 1024u)
#define BROWSER_BUDGET_US 30000000LL

static int browser_proxy_valid(const char *proxy) {
  const char *host, *p, *colon = NULL;
  size_t n;
  unsigned int port = 0;
  if (!proxy || strncmp(proxy, "http://", 7) != 0)
    return 0;
  host = proxy + 7;
  n = strnlen(host, 256);
  if (!n || n == 256 || strchr(host, '/') || strchr(host, '@') || strchr(host, '?') ||
      strchr(host, '#'))
    return 0;
  for (p = host; *p; ++p) {
    if (*p == ':') {
      if (colon)
        return 0;
      colon = p;
    } else if (!ascii_alnum((unsigned char)*p) && *p != '.' && *p != '-')
      return 0;
  }
  if (!colon || colon == host || !colon[1])
    return 0;
  for (p = colon + 1; *p; ++p) {
    if (*p < '0' || *p > '9')
      return 0;
    unsigned int digit = (unsigned int)(*p - '0');
    if (port > (65535u - digit) / 10u)
      return 0;
    port = port * 10u + digit;
  }
  return port > 0;
}

static int browser_target_valid(const char *target) {
  const char *authority, *end, *p;
  size_t n;
  if (!target || strncmp(target, "http://", 7) != 0)
    return 0;
  n = strnlen(target, URL_CAP);
  if (n < 9 || n == URL_CAP)
    return 0;
  authority = target + 7;
  end = authority + strcspn(authority, "/?");
  if (end == authority || memchr(authority, '@', (size_t)(end - authority)))
    return 0;
  for (p = target; *p; ++p) {
    unsigned char c = (unsigned char)*p;
    if (c <= 32 || c >= 127 || c == '\\' || c == '#')
      return 0;
  }
  return 1;
}

static CURLcode configure_browser(CURL *easy, const char *proxy, const char *target,
                                  struct transfer *t) {
  CURLcode cc;
  SceInt64 remaining = t->deadline - sceKernelGetSystemTimeWide();
  long timeout_ms;
  if (remaining <= 0) {
    t->failure = NET_ERR_TIMEOUT;
    return CURLE_OPERATION_TIMEDOUT;
  }
  timeout_ms = (long)((remaining + 999) / 1000);
#define BSET(option, value)                                                                          \
  do {                                                                                              \
    cc = curl_easy_setopt(easy, (option), (value));                                                 \
    if (cc != CURLE_OK)                                                                             \
      return cc;                                                                                    \
  } while (0)
  BSET(CURLOPT_URL, target);
  BSET(CURLOPT_PROTOCOLS, (long)CURLPROTO_HTTP);
  BSET(CURLOPT_REDIR_PROTOCOLS, (long)CURLPROTO_HTTP);
  BSET(CURLOPT_FOLLOWLOCATION, 0L);
  BSET(CURLOPT_MAXREDIRS, 0L);
  BSET(CURLOPT_PROXY, proxy);
  BSET(CURLOPT_PROXYTYPE, (long)CURLPROXY_HTTP);
  BSET(CURLOPT_PROXYAUTH, (long)CURLAUTH_NONE);
  BSET(CURLOPT_NETRC, (long)CURL_NETRC_IGNORED);
  BSET(CURLOPT_HTTP_VERSION, (long)CURL_HTTP_VERSION_1_1);
  BSET(CURLOPT_NOSIGNAL, 1L);
  BSET(CURLOPT_CONNECTTIMEOUT_MS, timeout_ms < 8000 ? timeout_ms : 8000L);
  BSET(CURLOPT_TIMEOUT_MS, timeout_ms);
  BSET(CURLOPT_TCP_KEEPALIVE, 1L);
  BSET(CURLOPT_BUFFERSIZE, 4096L);
  BSET(CURLOPT_ACCEPT_ENCODING, "identity");
  BSET(CURLOPT_HTTP_CONTENT_DECODING, 0L);
  BSET(CURLOPT_FAILONERROR, 0L);
  BSET(CURLOPT_USERAGENT, "Animori-PSP/0.4");
  BSET(CURLOPT_WRITEFUNCTION, write_cb);
  BSET(CURLOPT_WRITEDATA, t);
  BSET(CURLOPT_HEADERFUNCTION, header_cb);
  BSET(CURLOPT_HEADERDATA, t);
  BSET(CURLOPT_NOPROGRESS, 0L);
  BSET(CURLOPT_XFERINFOFUNCTION, progress_cb);
  BSET(CURLOPT_XFERINFODATA, t);
  BSET(CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)BROWSER_RESPONSE_MAX);
#undef BSET
  return CURLE_OK;
}

/* This deliberately sends ordinary HTTP proxy requests. Never call this for
 * credentials unless the user has reviewed and accepted the bridge warning. */
int net_browser_request(const char *proxy, const char *target, const char *method,
                        const char *form_body, char *out, size_t cap) {
  struct transfer t;
  struct curl_slist *headers = NULL, *next;
  CURL *easy;
  CURLcode cc;
  size_t body_len = 0;
  long status = 0;
  int rc;
  if (out && cap)
    out[0] = '\0';
  last_error[0] = '\0';
  if (!out || cap < 2 || !browser_proxy_valid(proxy) || !browser_target_valid(target) ||
      !method || (strcmp(method, "GET") && strcmp(method, "POST")))
    return errorf(NET_ERR_ARGUMENT, "Invalid bridge, HTTP target, or browser method");
  if (form_body)
    body_len = strnlen(form_body, BROWSER_BODY_MAX + 1u);
  if (body_len > BROWSER_BODY_MAX || (!strcmp(method, "GET") && body_len))
    return errorf(NET_ERR_ARGUMENT, "Form body exceeds 8 KiB or was supplied with GET");
  rc = ready();
  if (rc < 0)
    return rc;
  headers = curl_slist_append(NULL, "Accept: text/html,application/xhtml+xml,text/plain,*/*");
  if (!headers)
    return errorf(NET_ERR_TRANSPORT, "Cannot allocate browser headers");
  next = curl_slist_append(headers, "Accept-Encoding: identity");
  if (!next) {
    curl_slist_free_all(headers);
    return errorf(NET_ERR_TRANSPORT, "Cannot allocate browser headers");
  }
  headers = next;
  next = curl_slist_append(headers, "Expect:");
  if (!next) {
    curl_slist_free_all(headers);
    return errorf(NET_ERR_TRANSPORT, "Cannot allocate browser headers");
  }
  headers = next;
  if (!strcmp(method, "POST")) {
    next = curl_slist_append(headers, "Content-Type: application/x-www-form-urlencoded");
    if (!next) {
      curl_slist_free_all(headers);
      return errorf(NET_ERR_TRANSPORT, "Cannot allocate form headers");
    }
    headers = next;
  }
  memset(&t, 0, sizeof(t));
  t.out = out;
  t.cap = cap;
  t.limit = cap - 1;
  if (t.limit > BROWSER_RESPONSE_MAX)
    t.limit = BROWSER_RESPONSE_MAX;
  t.deadline = sceKernelGetSystemTimeWide() + BROWSER_BUDGET_US;
  easy = curl_easy_init();
  if (!easy) {
    curl_slist_free_all(headers);
    return errorf(NET_ERR_TRANSPORT, "Cannot allocate browser request");
  }
  cc = configure_browser(easy, proxy, target, &t);
  if (cc == CURLE_OK)
    cc = curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers);
  if (cc == CURLE_OK && !strcmp(method, "POST"))
    cc = curl_easy_setopt(easy, CURLOPT_POSTFIELDS, form_body ? form_body : "");
  if (cc == CURLE_OK && !strcmp(method, "POST"))
    cc = curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)body_len);
  if (cc == CURLE_OK && !strcmp(method, "POST"))
    cc = curl_easy_setopt(easy, CURLOPT_CUSTOMREQUEST, "POST");
  if (cc == CURLE_OK)
    cc = curl_easy_perform(easy);
  curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &status);
  curl_easy_cleanup(easy);
  curl_slist_free_all(headers);
  if (cancelled())
    t.failure = NET_ERR_CANCELLED;
  if (cc != CURLE_OK || t.failure)
    return transfer_error(cc, &t);
  if (status < 100 || status > 599)
    return errorf(NET_ERR_HTTP, "Bridge returned no valid HTTP status");
  if (status < 200 || status >= 300)
    return errorf((int)status, "HTTP %ld %s; response body is in the caller buffer", status,
                  http_reason(status));
  last_error[0] = '\0';
  return (int)status;
}
