# PSP HTTPS network module

`src/network/net.c` owns the PSP infrastructure network stack and performs blocking HTTPS calls through the installed curl 7.64.1/mbedTLS libraries. Call it from one worker PSP thread. The module does not create a thread, select a new Wi-Fi network, run a server, or change XMB settings.

## API and ownership

Include `net.h`. These are the public signatures:

```c
int net_init(void);
int net_connect(int profile);
int net_request(const char *base, const char *method, const char *path,
                const char *json_body, const char *bearer,
                char *out, size_t cap);
int net_download(const char *base, const char *path,
                 const char *destination, size_t max_bytes);
void net_cancel(void);
void net_clear_cancel(void);
void net_shutdown(void);
const char *net_error(void);
int net_connected(void);
```

`net_init()` and `net_connect()` return `0` on success and `-1` on failure. `net_request()` returns the HTTP status, including non-2xx statuses, or a negative module error. `net_download()` returns `0` only after a complete file has been published; otherwise it returns a negative error.

| Negative error | Meaning |
| --- | --- |
| `NET_ERR_ARGUMENT` (-1) | Invalid arguments, URL, method, token or size |
| `NET_ERR_INIT` (-2) | Network not initialized |
| `NET_ERR_CONNECTION` (-3) | WLAN/APCTL is not connected |
| `NET_ERR_CANCELLED` (-4) | Cancellation requested |
| `NET_ERR_TRANSPORT` (-5) | curl allocation, configuration or transport failure |
| `NET_ERR_TOO_LARGE` (-6) | Response/download exceeds its limit |
| `NET_ERR_IO` (-7) | File creation, write, flush, synchronization, close or rename failure |
| `NET_ERR_TLS` (-8) | Certificate, trust store or TLS handshake failure |
| `NET_ERR_HTTP` (-9) | Invalid HTTP result or unacceptable download response |
| `NET_ERR_TIMEOUT` (-10) | Operation timed out |
| `NET_ERR_ENCODING` (-11) | Server returned a non-identity content encoding |

Serialize initialization, connection, requests, downloads and shutdown on the same worker. Keep request strings and the output buffer alive until the blocking call returns. Start with a worker stack of at least 128 KiB and measure stack/heap usage on hardware; this is a starting configuration, not a measured guarantee. TLS and CA parsing also allocate heap memory.

Only `net_cancel()` and `net_clear_cancel()` are cross-thread flag operations. They use atomic integer loads/stores and do not call curl or tear down sockets. Cancellation remains set until explicitly cleared. Do not clear it while the old operation is still running. After cancelling, wait for the worker to return before calling `net_shutdown()`. Shutdown also sets cancellation; clear it before beginning a new session.

`net_error()` returns static, bounded text. Read/copy it after worker completion; it is not a concurrent error-reporting channel. Success clears the message. Failed initialization preserves the failing step and PSP error code through cleanup. HTTP errors report a numeric status and a fixed reason; the API response body remains in the caller's buffer. The module does not copy untrusted server text, URLs, queries or bearer tokens into this message and has no network logging.

`net_connected()` checks initialization, the physical WLAN switch and APCTL `GOT_IP`. It does not prove DNS, Internet, or service availability. Call it on the owner thread, or while that thread is idle; it is not a cross-thread lifecycle synchronization primitive.

## Initialization and PSP system connection dialog

Initialization loads `PSP_NET_MODULE_COMMON`, then `PSP_NET_MODULE_INET`, using `sceUtilityLoadNetModule()`. It then calls:

```c
sceNetInit(128 * 1024, 0x30, 4096, 0x30, 4096);
sceNetInetInit();
sceNetResolverInit();
sceNetApctlInit(0x8000, 0x30);
curl_global_init(CURL_GLOBAL_DEFAULT);
```

Each PSP result is checked for a negative error and curl for `CURLE_OK`. Successful ownership is recorded at every step. Failure unwinds only completed, owned steps in reverse order. A second successful `net_init()` is a no-op; it does not initialize the stack twice. Do not initialize these facilities independently elsewhere in the application. An externally initialized stack/module is not silently adopted.

`net_connect()` remains available to callers that need to connect a known infrastructure profile index from `1` through `10`. Profiles must already be configured and usable in XMB. It checks the WLAN switch before connecting and throughout polling, uses a 20-second monotonic budget with 100 ms polling, and disconnects a failed/cancelled attempt. Animori's settings screen does not use that fixed-profile path: it launches Sony's native `sceUtilityNetconf` connection dialog so the user can choose and connect using the PSP system UI.

In the PSP app, open **Settings**, select **PSP 기본 네트워크 연결**, and press Circle to launch it. Inside the native dialog, the confirm button follows the PSP's configured Circle/Cross preference. The system dialog handles access-point selection, saved profiles and connection. When it closes, Animori reuses the connection reported by APCTL; catalog, login and other network actions do not silently reconnect a fixed profile. If no IP connection is active, they show the network module's specific connection error. The saved profile number retained in older settings files is no longer used by the app UI or network worker.

AP/router compatibility remains a hardware matter: use an access point and security configuration the PSP itself supports. This module cannot add support for newer Wi-Fi radios or security modes.

## HTTPS and URL rules

The base must begin with the exact lowercase string `https://`. An ASCII DNS name or IPv4-style hostname and an optional decimal port `1..65535` are accepted. IPv6 literals, URL credentials, authority escapes, base queries, fragments and malformed host labels are rejected. The base may include a fixed path prefix.

New installs use the shared API origin `https://animori-api.vercel.app`. If an older `data/settings.bin` or `server.txt` contains one of the shipped example placeholders, startup migrates it to this origin and saves the updated settings. A real HTTPS URL in `server.txt` continues to override the built-in origin.

The request path is relative to that prefix. One leading slash is allowed; it does not reset the base prefix. For example, base `https://service.example/api/` plus path `/catalog` produces `https://service.example/api/catalog`. Empty paths are allowed and produce the base's directory URL. The complete URL must fit in 2,048 bytes including its NUL terminator.

Absolute URLs, a leading `//`, doubled path slashes, `.`/`..` segments, fragments, backslashes, whitespace and control characters are rejected. Percent escapes must be well formed. Escaped path dots, separators, colons, question marks, fragments and percent signs are rejected conservatively, including double-encoded traversal patterns. Queries may contain correctly escaped data; they cannot replace the authority. Non-ASCII URL text must be percent encoded. The configured base is trusted application/user configuration; accepting it does not establish a domain allowlist.

Every easy handle is configured with:

```c
CURLOPT_PROTOCOLS       = CURLPROTO_HTTPS
CURLOPT_REDIR_PROTOCOLS = CURLPROTO_HTTPS
CURLOPT_FOLLOWLOCATION  = 0
CURLOPT_SSL_VERIFYPEER  = 1
CURLOPT_SSL_VERIFYHOST  = 2
CURLOPT_SSLVERSION      = CURL_SSLVERSION_TLSv1_2 /* Minimum TLS 1.2. */
CURLOPT_CAINFO          = "assets/cacert.pem"
CURLOPT_HTTP_VERSION    = CURL_HTTP_VERSION_1_1
CURLOPT_ACCEPT_ENCODING = "identity"
```

Redirects are not followed, even to another HTTPS URL. Environment proxies and netrc credentials are disabled. Content decompression is disabled, and non-identity `Content-Encoding` is rejected. API receive buffering is 4 KiB; download buffering is 16 KiB. TCP keepalive is requested, but each attempt owns a fresh easy handle rather than a persistent connection pool.

There is no HTTP authentication path, TLS downgrade fallback, trust-all mode, or disabled hostname check. A TLS error is a failure. The shipped CA bundle must be present at `assets/cacert.pem` relative to the application's current working directory. The parent must arrange that directory before invoking the module. Maintain the CA bundle as a packaged asset; this module does not download or replace it.

The PSP RTC date and time must be correct before connection. Certificate validity checks depend on that clock. Set the system date/time in XMB; do not bypass validation to compensate for an incorrect clock.

The installed library/header set supports a TLS 1.2 configuration. Modern service compatibility, SNI behavior, certificate-chain handling and available cipher suites have **not been tested on PSP hardware**. A TLS-1.3-only endpoint will require a compatible server configuration or different client TLS support. Successful compilation/linking is not evidence that a production HTTPS service works on a PSP.

## Requests, buffers and retries

Only the exact methods `GET`, `POST` and `DELETE` are accepted. GET bodies are rejected. POST/DELETE can receive a JSON string of up to 64 KiB, or a null pointer for an empty body. Every API call includes `Content-Type: application/json`. A nonempty bearer produces `Authorization: Bearer ...`; tokens are limited to 1,024 characters and the bearer token alphabet. Header-injection characters are rejected. A null/empty bearer sends no authorization header.

`out` must be nonnull and `cap` must be at least one. At most `cap - 1` response bytes are stored, followed by a NUL. A one-byte buffer can hold only an empty response. An oversized response is rejected rather than silently truncated. A valid output buffer is initialized to an empty string even when argument validation fails. After a transport failure it may contain a bounded partial response, which the caller must not treat as valid JSON. A retry clears the old partial response first.

For a complete non-2xx response, inspect both the positive HTTP status and the response body. The body is untrusted and may contain secrets: parse expected JSON fields, sanitize text for display and never log authentication responses blindly. `net_error()` deliberately does not echo it.

The connection timeout is at most five seconds. API transfers share a 12-second monotonic budget across both attempts; the second curl timeout receives only the remaining budget. A GET is retried once only for selected transport errors: DNS resolution, connection, send/receive, empty reply, timeout and partial-file errors. No HTTP status triggers a retry. Certificate, encoding, size, cancellation and write errors are not retried. POST and DELETE are never retried by the module.

GET URLs whose decoded path ends in `/auth/qr/status` are never retried, including a base prefix, query, escaped letters or trailing slash. One call means one status-poll attempt; the parent decides when to poll again.

Curl timeout/progress callbacks cannot forcibly interrupt a blocking PSP firmware call, synchronous DNS resolution, or memory-card I/O. The installed curl feature metadata does not advertise asynchronous DNS. The configured budgets therefore bound curl/progress-managed work, not a measured hard real-time cancellation latency on hardware. Cancellation is observed in progress, header and body callbacks, connection polling, and before/after transfer stages.

## Complete downloads, not streaming or resume

Downloads are unauthenticated GETs to the same validated HTTPS base. Use only content you are permitted to download. A lawful small `test.amv` is an appropriate integration fixture. `max_bytes` must be between one byte and `NET_DOWNLOAD_MAX_BYTES` (16 MiB). This function does not verify the AMV container or codec; the player must do that separately.

The destination is a trusted caller-supplied filesystem path shorter than 1,024 bytes. Its parent directory must already exist. Each attempt opens `<destination>.part` in `wb` mode, starting at zero. Only a nonempty, complete HTTP 200 identity-encoded response may be published. HTTP 206 and any `Content-Range` are rejected. There is no `Range` header and no append/resume support, so a server returning HTTP 200 can never corrupt an appended partial file.

A download gets at most two attempts, sharing a 90-second monotonic budget. The second attempt is a restart and is allowed only for the same selected transport errors, never for an HTTP response, file error, size violation or cancellation. Progress checks advertised/received size; the write callback independently enforces the byte limit when Content-Length is missing or inaccurate.

After success, the module checks `fflush()`, `fsync(fileno(file))` and `fclose()` before calling `rename(partial, destination)`. The installed PSP libc glue provides `fsync()` through device synchronization. Publication uses a same-directory rename, never copy-overwrite or deletion of the destination first. If the filesystem refuses replacement of an existing destination, the call returns an I/O error rather than deliberately removing that file. Rename atomicity and power-loss durability ultimately depend on the PSP filesystem; they have not been tested here.

Failed opened attempts close and best-effort remove the partial file. A stale `.part` left by a crash is ignored/truncated on the next attempt, not resumed. A cancellation before opening a file does not scan/remove old partials. An I/O failure can also prevent partial-file deletion. Do not expose `.part` files to the player. This is a complete-file downloader, not a live-streaming API.

## PSP compilation and linking

The network module is part of the integrated PSP application. The `Makefile` includes `src/network/net.o` and links curl, mbedTLS and the required PSP networking libraries. Build and emulator-test the complete application using the commands in the repository root `README.md`. The isolated module compile below is a diagnostic, not a required application build step.

The installed compiler is `/home/ubuntu/pspdev/bin/psp-gcc` (GCC 15.2.0). This module-only command was run successfully, with no warnings or errors:

```sh
cd psp-client
export PSPDEV=/path/to/pspdev
export PATH="$PSPDEV/bin:$PATH"
mkdir -p /tmp/laftel-net-check
psp-gcc -O2 -G0 -Wall -Wextra -Werror -std=gnu99 \
  -D_PSP_FW_VERSION=660 \
  -Iinclude \
  -I"$PSPDEV/psp/sdk/include" \
  -I"$PSPDEV/psp/include" \
  -c src/network/net.c -o /tmp/laftel-net-check/net.o
```

Required library search paths and a tested dependency group are:

```sh
-L/home/ubuntu/pspdev/psp/lib \
-L/home/ubuntu/pspdev/psp/sdk/lib \
-Wl,--start-group \
-lcurl -lmbedtls -lmbedx509 -lmbedcrypto -lz \
-lpthreadglue -lpthread -lcglue \
-lpsputility -lpsprtc -lpspnet -lpspnet_inet \
-lpspnet_resolver -lpspnet_apctl -lpspwlan \
-Wl,--end-group
```

The normal `psp-gcc` specs also supply libc, libm, libgcc and PSP user/runtime libraries. If constructing a custom link without those specs, account for those dependencies too. A static library group avoids ordering problems between curl, TLS and PSP glue dependencies. The installed `curl-config --static-libs` output contains a stale build-machine absolute path and a CMake `-lZLIB::ZLIB` artifact; use the real installed paths and `-lz` above.

A separate minimal PRX-style link probe was compiled and linked outside the project, using `prxspecs`, `linkfile.prx`, `prxexports.o`, the network object and the dependency group above. This was a link check only; the probe was not executed.

```text
psp-size /tmp/laftel-net-check/net.o
   text   data   bss    dec    hex
  13570      0   232  13802   35ea

psp-size /tmp/laftel-net-check/net-link-probe.elf
   text   data    bss      dec      hex
1109216   2568  37312  1149096   1188a8
```

Object/link sizes above describe the checked build, not total runtime TLS/CA memory usage.

## Checks completed and hardware checklist

An isolated host harness passed **119 deterministic checks** under AddressSanitizer and UndefinedBehaviorSanitizer. It used the module source with mocked PSP APIs and no HTTP/Wi-Fi calls. Checks covered URL/credential/traversal rejection, bearer-header rejection, NUL/capacity bounds, overflow handling, compressed/partial-response rejection, cancellation, progress size/deadline checks, retry classification, initialization failure cleanup, idempotent initialization, profile selection, switch-off behavior, duplicate connection prevention and a mocked 20-second connection timeout.

The temporary check artifacts are in `/tmp/laftel-net-check/`, outside the three implementation files. They are not production or hardware tests. No PSP emulator/hardware network result, live server result, download filesystem result, or modern endpoint compatibility result is claimed.

Before release, perform these checks on the actual PSP with a controlled HTTPS service:

1. Package the CA bundle, set the working directory and correct RTC, choose a valid XMB profile, then connect. Repeat with the switch off, a missing profile, unavailable AP, profile changes, cancellation and repeated initialization/shutdown.
2. Verify a trusted certificate and matching hostname succeeds. Verify a self-signed/expired certificate, wrong hostname, missing CA bundle, incorrect RTC and TLS-below-1.2-only server fail without fallback.
3. Exercise JSON GET/POST/DELETE, an empty 204, 401/403/404/429/500 bodies, exact output capacity, oversize responses and gzip despite an identity request. Confirm redirects never reach their target.
4. Count server attempts: ordinary GET transport failure permits one retry; POST, DELETE and QR status polling permit none. Exercise cancellation and the configured deadlines, especially DNS stalls, and measure actual latency.
5. Download a permitted nonempty `test.amv` below the limit, then test an oversized body, chunked oversize, interrupted transfer, retry, unsolicited 206, Content-Range, HTTP 404, full/read-only memory card, existing destination and cancellation. Confirm only a successful complete file is visible at the destination.
6. Measure worker stack, TLS/CA heap use and memory-card rename/synchronization behavior. Keep tokens, auth queries and response secrets out of UI/debug logs.
