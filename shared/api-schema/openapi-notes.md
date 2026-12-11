# Laftel-PSP Backend API Notes

This API serves a fictional, local test catalog only. It is an independent anime-discovery backend and does not call or represent any official Laftel API. Base path: `/api/v1`. API POST requests require `Content-Type: application/json` (send `{}` for bodyless POST operations such as QR creation). Authenticated requests use `Authorization: Bearer <session_token>`; there are no auth cookies. Responses have an `X-Response-Bytes` header and JSON payloads are capped at 65,536 serialized bytes. Catalog list endpoints default to 20 results and accept at most 50 per page.

## Catalog

- `GET /anime?q=&genre=&year=&type=&limit=20&offset=0` — returns `{"items":[Anime],"total":N}`. Search matches title, Korean original title, synopsis, and studio. Filters can be combined; `genre` is one exact genre and `type` matches TV/OVA/Movie/ONA/Special case-insensitively.
- `GET /anime/{anime_id}` — full anime object, including seasons; each season includes its episodes.
- `GET /anime/{anime_id}/episodes?season=1` — returns `{"items":[Episode]}`; season is optional.
- `GET /psp/catalog?limit=20&offset=0` — PSP-oriented flat entries with one first episode per anime: `{"items":[{"id","title","original_title","genre","year","type","studio","synopsis","poster_url","episode_id","episode_title","duration","video_url"}],"total":N}`.
- `GET /categories` — `{"items":[{"id":"slice-of-life","name":"Slice of Life"}]}`.
- `GET /healthz` — `{"status":"ok"}`.

`Anime` has fields `id`, `title`, `original_title`, `genres` (array), `year`, `type`, `studio`, `synopsis`, `poster_url`, `seasons` (array of `{id,number,title}` in list responses), and `featured` (boolean). Full detail adds `episodes` arrays within seasons. An `Episode` has `id`, `anime_id`, `number`, `title`, `duration` (seconds), and `video_url`. Seeded media references are relative paths such as `/media/poster1.jpg` and `/media/test.amv`; media files are optional and provided by the parent project.

## Web account and session routes

- `POST /auth/register` and `POST /auth/login` — JSON `{email,password}`; password length 10–128. Return `{session_token,user:{id,email,created_at}}`. Passwords are scrypt-hashed with individual random salts. Duplicate signup gives a generic conflict response. There are no seeded accounts.
- `POST /auth/logout` — authenticated; revokes the presented session.
- `GET /me` — returns `{user,scope}`. Scopes are `web` or `psp`.
- `GET /me/devices` — **web scope only**, returns `{items:[{id,label,created_at}]}`.
- `DELETE /me/devices/{device_id}` — **web scope only**, owner-restricted; removes that device and revokes its associated PSP session.

## PSP QR pairing

1. PSP calls `POST /auth/qr` without auth, with JSON `{}`. Response is `{id,poll_token,approval_url,user_code,expires_at,expires_in}` (`expires_in` is 150 seconds). The URL is `PUBLIC_BASE_URL/auth/device#<approval_token>`. Only the approval secret is in the URL fragment; `poll_token` is separate and must never be included in the QR.
2. The web client reads the fragment in its browser, then sends `POST /auth/qr/inspect` with `{approval_token}` and a Bearer **web** session. Inspect is read-only and returns `{id,code,status,expires_at}`.
3. The signed-in web user explicitly approves with `POST /auth/qr/approve`, Bearer **web** session, body `{approval_token,approve:true,user_code}`. `approve:false` rejects; `POST /auth/qr/reject` with `{approval_token,user_code}` is an equivalent explicit rejection shortcut. Both decisions require the exact displayed six-digit code.
4. PSP polls `GET /auth/qr/status?id=<id>&poll_token=<poll_token>`. Status is one of `pending`, `approved`, `expired`, `cancelled`, `rejected`, or `consumed`. The first poll after approval atomically consumes the request and returns `{status:"consumed",session_token}`. A subsequent poll returns only `{status:"consumed"}`. The PSP session cannot be fetched using the approval secret. If it is not polled before expiry, approval expires without creating a session.
5. PSP can cancel its pending/approved request using `POST /auth/qr/cancel?id=<id>&poll_token=<poll_token>` with JSON `{}`.

Poll and approval tokens are independent cryptographic 32-byte random secrets, stored as hashes. Token checks use constant-time digest comparison; SQLite `BEGIN IMMEDIATE` serializes state transitions. HTTPS is required for public `PUBLIC_BASE_URL`; `DEVELOPMENT_HTTP=1` relaxes this only for localhost/loopback. HTTPS must be terminated/configured by a real reverse proxy; the API does not imply that native PSP TLS support has been verified.

## Favorites and history

Both web and PSP sessions may use these routes. Results are scoped to the authenticated account.

- `GET /me/favorites` — `{items:[Anime]}`.
- `POST /me/favorites` — body `{anime_id}`; idempotently adds favorite.
- `DELETE /me/favorites/{anime_id}` — removes favorite.
- `GET /me/history` — `{items:[{anime_id,episode_id,position,duration,updated_at,anime_title,episode_title}]}`.
- `POST /me/history` — body `{anime_id,episode_id,position,duration}`; stores/resumes the episode record.
- `DELETE /me/history/{episode_id}` — removes that account's playback record.

Positions and durations are nonnegative/positive integer seconds bounded to one day; position cannot exceed duration. Anime/episode references must exist and match.

## Errors, configuration, security

Standard errors use FastAPI JSON `{detail:...}`. Invalid/missing bearer is 401, insufficient scope 403, missing resource 404, invalid QR state/code 4xx, and invalid public URL configuration at QR creation 503. `/media` serves files only from configured `MEDIA_DIR`; `/auth/device` serves the configured `WEB_DIST/index.html`, or a setup placeholder when no web build is available. CORS is disabled unless exact origins are configured; wildcard origins/credentialed CORS are prohibited. API writes accept JSON only, avoiding cookie-based CSRF exposure. In-memory rate limits are 8 requests/minute per IP+path for register/login and 90 for other API paths. Avoid access logs containing QR status query strings; launch Uvicorn with `--no-access-log` or configure equivalent redaction. This process-local limiter is not a distributed production control.
