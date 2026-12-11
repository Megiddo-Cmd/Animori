PRAGMA foreign_keys = ON;

CREATE TABLE IF NOT EXISTS anime (
    id TEXT PRIMARY KEY,
    title TEXT NOT NULL CHECK(length(title) BETWEEN 1 AND 160),
    original_title TEXT NOT NULL CHECK(length(original_title) BETWEEN 1 AND 160),
    genres TEXT NOT NULL CHECK(json_valid(genres)),
    year INTEGER NOT NULL CHECK(year BETWEEN 1900 AND 2100),
    type TEXT NOT NULL CHECK(type IN ('TV','OVA','Movie','ONA','Special')),
    studio TEXT NOT NULL CHECK(length(studio) BETWEEN 1 AND 120),
    synopsis TEXT NOT NULL CHECK(length(synopsis) <= 1000),
    poster_url TEXT NOT NULL CHECK(length(poster_url) <= 256),
    featured INTEGER NOT NULL DEFAULT 0 CHECK(featured IN (0,1))
);

CREATE TABLE IF NOT EXISTS seasons (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    anime_id TEXT NOT NULL REFERENCES anime(id) ON DELETE CASCADE,
    number INTEGER NOT NULL CHECK(number BETWEEN 1 AND 100),
    title TEXT NOT NULL CHECK(length(title) <= 120),
    UNIQUE(anime_id, number)
);

CREATE TABLE IF NOT EXISTS episodes (
    id TEXT PRIMARY KEY,
    anime_id TEXT NOT NULL REFERENCES anime(id) ON DELETE CASCADE,
    season_id INTEGER NOT NULL REFERENCES seasons(id) ON DELETE CASCADE,
    number INTEGER NOT NULL CHECK(number BETWEEN 1 AND 1000),
    title TEXT NOT NULL CHECK(length(title) BETWEEN 1 AND 180),
    duration INTEGER NOT NULL CHECK(duration BETWEEN 1 AND 86400),
    video_url TEXT NOT NULL CHECK(length(video_url) <= 256),
    UNIQUE(season_id, number)
);

CREATE TABLE IF NOT EXISTS users (
    id TEXT PRIMARY KEY,
    email TEXT NOT NULL UNIQUE COLLATE NOCASE CHECK(length(email) BETWEEN 3 AND 254),
    password_salt BLOB NOT NULL CHECK(length(password_salt) = 16),
    password_hash BLOB NOT NULL CHECK(length(password_hash) = 32),
    created_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS sessions (
    token_hash TEXT PRIMARY KEY CHECK(length(token_hash) = 64),
    user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    scope TEXT NOT NULL CHECK(scope IN ('web','psp')),
    created_at REAL NOT NULL,
    expires_at REAL NOT NULL,
    revoked INTEGER NOT NULL DEFAULT 0 CHECK(revoked IN (0,1))
);
CREATE INDEX IF NOT EXISTS sessions_user_idx ON sessions(user_id);

CREATE TABLE IF NOT EXISTS qr_requests (
    id TEXT PRIMARY KEY,
    poll_hash TEXT NOT NULL UNIQUE CHECK(length(poll_hash) = 64),
    approval_hash TEXT NOT NULL UNIQUE CHECK(length(approval_hash) = 64),
    user_code TEXT NOT NULL CHECK(length(user_code) = 6),
    status TEXT NOT NULL CHECK(status IN ('pending','approved','expired','cancelled','rejected','consumed')),
    user_id TEXT REFERENCES users(id) ON DELETE SET NULL,
    created_ts REAL NOT NULL,
    expires_ts REAL NOT NULL
);
CREATE INDEX IF NOT EXISTS qr_expiry_idx ON qr_requests(status, expires_ts);

CREATE TABLE IF NOT EXISTS devices (
    id TEXT PRIMARY KEY,
    user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    label TEXT NOT NULL CHECK(length(label) BETWEEN 1 AND 80),
    created_at TEXT NOT NULL,
    session_hash TEXT REFERENCES sessions(token_hash) ON DELETE SET NULL
);
CREATE INDEX IF NOT EXISTS devices_user_idx ON devices(user_id);

CREATE TABLE IF NOT EXISTS favorites (
    user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    anime_id TEXT NOT NULL REFERENCES anime(id) ON DELETE CASCADE,
    created_at TEXT NOT NULL,
    PRIMARY KEY(user_id, anime_id)
);
CREATE INDEX IF NOT EXISTS favorites_user_idx ON favorites(user_id, created_at);

CREATE TABLE IF NOT EXISTS history (
    user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    anime_id TEXT NOT NULL REFERENCES anime(id) ON DELETE CASCADE,
    episode_id TEXT NOT NULL REFERENCES episodes(id) ON DELETE CASCADE,
    position INTEGER NOT NULL CHECK(position BETWEEN 0 AND 86400),
    duration INTEGER NOT NULL CHECK(duration BETWEEN 1 AND 86400),
    updated_at TEXT NOT NULL,
    PRIMARY KEY(user_id, episode_id)
);
CREATE INDEX IF NOT EXISTS history_user_idx ON history(user_id, updated_at);
