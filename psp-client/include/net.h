#ifndef LAFTEL_PSP_NET_H
#define LAFTEL_PSP_NET_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* net_request returns an HTTP status, or one of these negative errors.
 * net_download returns zero, or a negative error. init/connect return 0/-1.
 */
enum {
  NET_ERR_ARGUMENT = -1,
  NET_ERR_INIT = -2,
  NET_ERR_CONNECTION = -3,
  NET_ERR_CANCELLED = -4,
  NET_ERR_TRANSPORT = -5,
  NET_ERR_TOO_LARGE = -6,
  NET_ERR_IO = -7,
  NET_ERR_TLS = -8,
  NET_ERR_HTTP = -9,
  NET_ERR_TIMEOUT = -10,
  NET_ERR_ENCODING = -11
};

#define NET_DOWNLOAD_MAX_BYTES (16u * 1024u * 1024u)

/* Single owner/worker thread: serialize init, connect, request, download and
 * shutdown. Do not initialize the PSP network stack elsewhere. init is
 * idempotent. All transfers are blocking; never run them in the UI thread.
 */
int net_init(void);
int net_connect(int profile); /* Existing XMB infrastructure profile: 1..10. */
int net_request(const char *base, const char *method, const char *path, const char *json_body,
                const char *bearer, char *out, size_t cap);
/* Browser requests go to an HTTP forward proxy; the proxy upgrades upstream.
 * Only GET and POST are supported. The cleartext PSP-to-proxy hop is intentional. */
int net_browser_request(const char *proxy, const char *target, const char *method,
                        const char *form_body, char *out, size_t cap);
int net_download(const char *base, const char *path, const char *destination, size_t max_bytes);

/* These flag-only functions may be called from the UI thread. Cancellation
 * stays set until explicitly cleared; clear only after the worker has stopped.
 */
void net_cancel(void);
void net_clear_cancel(void);
void net_shutdown(void);     /* Only after the active blocking call has returned. */
const char *net_error(void); /* Static sanitized text; read after worker completion. */
int net_connected(void);     /* Current WLAN switch / APCTL GOT_IP, not Internet reachability. */

#ifdef __cplusplus
}
#endif

#endif
