from __future__ import annotations

import hashlib
import hmac
import json
import os
import re
import secrets
import time
import uuid
from datetime import datetime, timezone
from pathlib import Path
from threading import Lock
from typing import Any, Mapping
from urllib.parse import quote, urlsplit

from fastapi import Depends, FastAPI, Header, HTTPException, Query, Request
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import HTMLResponse, JSONResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel, ConfigDict, Field, field_validator, model_validator
from database import DB_INTEGRITY_ERRORS, DatabaseConnection, db_for, initialize_database, is_postgresql, normalize_database_url

BASE_DIR = Path(__file__).resolve().parent
MAX_RESPONSE_BYTES = 64 * 1024
TOKEN_BYTES = 32
QR_TTL_SECONDS = 150
SESSION_TTL_SECONDS = 30 * 24 * 60 * 60

SEED_ANIME = [
    ("a001", "Sky Lantern Archive", "하늘 등불 기록", ["Adventure", "Fantasy"], 2023, "TV", "Mirae Works", "A courier discovers that lanterns carry forgotten memories between floating islands.", 3, True),
    ("a002", "The Quiet Meteorologist", "고요한 기상관", ["Slice of Life", "Drama"], 2022, "TV", "Blue Finch Studio", "A young forecaster learns to read the weather and the silences of a coastal town.", 2, True),
    ("a003", "Moss-Covered Mecha Club", "이끼 낀 메카부", ["Comedy", "Sci-Fi"], 2024, "TV", "Copper Kite", "Students restore a tiny garden robot while their school faces an unexpected space-age rival.", 1, False),
    ("a004", "Paper Moon Detectives", "종이달 탐정단", ["Mystery", "Adventure"], 2021, "OVA", "Nightjar Pictures", "Two siblings solve impossible neighborhood mysteries with clues hidden in handmade maps.", 1, False),
    ("a005", "Tidepool Radio", "조수 웅덩이 라디오", ["Drama", "Music"], 2020, "TV", "Harborlight Animation", "An overnight radio host reconnects a scattered seaside community through requests and songs.", 2, True),
    ("a006", "Clockwork Orchard", "태엽 사과밭", ["Fantasy", "Romance"], 2025, "TV", "Amber Orchard Studio", "A clockmaker and an apprentice botanist race to save an orchard where time grows on trees.", 1, False),
    ("a007", "Orbiting Bento", "궤도 도시락", ["Comedy", "Sci-Fi"], 2023, "Movie", "Tiny Comet Films", "A rookie station chef turns an interplanetary food shortage into a recipe exchange.", 1, False),
    ("a008", "The Last Snow Postcard", "마지막 눈 엽서", ["Drama", "Fantasy"], 2019, "Movie", "Pinecone Animation", "A winter post carrier follows a trail of undelivered postcards to a village that vanished from maps.", 1, True),
    ("a009", "Napping Dragon, Busy Village", "낮잠 용과 바쁜 마을", ["Comedy", "Fantasy"], 2024, "TV", "Cloudstep Works", "A village's plans keep changing whenever the dragon on its hill wakes up hungry.", 2, False),
]


def now_iso(ts: float | None = None) -> str:
    return datetime.fromtimestamp(ts if ts is not None else time.time(), timezone.utc).isoformat().replace("+00:00", "Z")


def token_hash(token: str) -> str:
    return hashlib.sha256(token.encode("utf-8")).hexdigest()


def new_token() -> str:
    return secrets.token_urlsafe(TOKEN_BYTES)


def json_response(data: Any, status_code: int = 200) -> JSONResponse:
    raw = json.dumps(data, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    if len(raw) > MAX_RESPONSE_BYTES:
        raise HTTPException(status_code=413, detail="Response exceeds 64 KiB limit")
    return JSONResponse(content=data, status_code=status_code, headers={"X-Response-Bytes": str(len(raw))})


def initialize_catalog(target: str) -> None:
    with db_for(target) as db:
        db.execute("BEGIN IMMEDIATE")
        try:
            for anime in SEED_ANIME:
                aid, title, original, genres, year, kind, studio, synopsis, seasons, featured = anime
                db.execute("INSERT OR IGNORE INTO anime(id,title,original_title,genres,year,type,studio,synopsis,poster_url,featured) VALUES(?,?,?,?,?,?,?,?,?,?)",
                           (aid, title, original, db.json_value(genres), year, kind, studio, synopsis,
                            f"/media/poster{aid[1:]}.jpg", bool(featured)))
                for sn in range(1, seasons + 1):
                    db.execute("INSERT OR IGNORE INTO seasons(anime_id,number,title) VALUES(?,?,?)", (aid, sn, f"Season {sn}"))
                    row = db.execute("SELECT id FROM seasons WHERE anime_id=? AND number=?", (aid, sn)).fetchone()
                    season_id = row["id"]
                    episode_count = 3 if kind != "Movie" else 1
                    for ep in range(1, episode_count + 1):
                        db.execute("INSERT OR IGNORE INTO episodes(id,anime_id,season_id,number,title,duration,video_url) VALUES(?,?,?,?,?,?,?)",
                                   (f"{aid}-s{sn:02}-e{ep:02}", aid, season_id, ep,
                                    f"{title}: {['First Light','A Map of Clouds','The Long Way Home'][(ep-1)%3]}",
                                    8, "/media/test.amv"))
            db.execute("COMMIT")
        except Exception:
            if db.in_transaction:
                db.execute("ROLLBACK")
            raise


def user_public(row: Mapping[str, Any]) -> dict[str, Any]:
    return {"id": row["id"], "email": row["email"], "created_at": row["created_at"]}


def require_auth(request: Request, authorization: str | None = Header(default=None)) -> dict[str, Any]:
    if not authorization or not authorization.startswith("Bearer "):
        raise HTTPException(status_code=401, detail="Bearer session required", headers={"WWW-Authenticate": "Bearer"})
    token = authorization[7:].strip()
    if not token or len(token) > 256:
        raise HTTPException(status_code=401, detail="Invalid session")
    with db_for(request.app.state.db_target) as db:
        row = db.execute("SELECT s.token_hash,s.user_id AS id,s.user_id,s.scope,s.expires_at,s.revoked,u.email,u.created_at FROM sessions s JOIN users u ON u.id=s.user_id WHERE s.token_hash=?", (token_hash(token),)).fetchone()
    if row is None or row["revoked"] or row["expires_at"] <= time.time():
        raise HTTPException(status_code=401, detail="Invalid or expired session")
    return {"token_hash": row["token_hash"], "user_id": row["user_id"], "scope": row["scope"], "user": user_public(row)}


def require_web(auth: dict[str, Any] = Depends(require_auth)) -> dict[str, Any]:
    if auth["scope"] != "web":
        raise HTTPException(status_code=403, detail="Web session required")
    return auth


class Credentials(BaseModel):
    model_config = ConfigDict(extra="forbid")
    email: str = Field(min_length=3, max_length=254)
    password: str = Field(min_length=10, max_length=128)

    @field_validator("email")
    @classmethod
    def normalize_email(cls, value: str) -> str:
        val = value.strip().lower()
        if not re.fullmatch(r"[^\s@]+@[^\s@]+\.[^\s@]+", val):
            raise ValueError("Enter a valid email address")
        return val


class QRDecision(BaseModel):
    model_config = ConfigDict(extra="forbid")
    approval_token: str = Field(min_length=20, max_length=128)
    approve: bool
    user_code: str = Field(min_length=6, max_length=6, pattern=r"^\d{6}$")


class QRReject(BaseModel):
    model_config = ConfigDict(extra="forbid")
    approval_token: str = Field(min_length=20, max_length=128)
    user_code: str = Field(min_length=6, max_length=6, pattern=r"^\d{6}$")


class FavoriteBody(BaseModel):
    model_config = ConfigDict(extra="forbid")
    anime_id: str = Field(min_length=1, max_length=32)


class HistoryBody(BaseModel):
    model_config = ConfigDict(extra="forbid")
    anime_id: str = Field(min_length=1, max_length=32)
    episode_id: str = Field(min_length=1, max_length=64)
    position: int = Field(ge=0, le=86400)
    duration: int = Field(ge=1, le=86400)

    @model_validator(mode="after")
    def position_not_over_duration(self):
        if self.position > self.duration:
            raise ValueError("position must not exceed duration")
        return self


class QRInspect(BaseModel):
    model_config = ConfigDict(extra="forbid")
    approval_token: str = Field(min_length=20, max_length=128)


def password_hash(password: str, salt: bytes | None = None) -> tuple[bytes, bytes]:
    salt = salt or secrets.token_bytes(16)
    return salt, hashlib.scrypt(password.encode("utf-8"), salt=salt, n=2**14, r=8, p=1, dklen=32)


def approved_base_url(request: Request) -> str:
    base = request.app.state.public_base_url.rstrip("/")
    parsed = urlsplit(base)
    if parsed.scheme == "https" and parsed.netloc and not parsed.username and not parsed.password:
        return base
    loopback = parsed.hostname in {"localhost", "127.0.0.1", "::1"}
    if request.app.state.development_http and parsed.scheme == "http" and parsed.netloc and loopback and not parsed.username and not parsed.password:
        return base
    raise HTTPException(status_code=503, detail="PUBLIC_BASE_URL must use HTTPS (HTTP loopback requires DEVELOPMENT_HTTP=1)")


def expire_qr(db: DatabaseConnection, row: Mapping[str, Any], now: float) -> str:
    status = row["status"]
    if status in ("pending", "approved") and row["expires_ts"] <= now:
        db.execute("UPDATE qr_requests SET status='expired' WHERE id=? AND status=?", (row["id"], status))
        return "expired"
    return status


def create_app(db_path: str | None = None, *, database_url: str | None = None,
               public_base_url: str | None = None, development_http: bool | None = None,
               cors_origins: list[str] | None = None, web_dist: str | None = None,
               media_dir: str | None = None) -> FastAPI:
    if db_path is not None and database_url is not None:
        raise ValueError("Set either db_path or database_url, not both")
    if database_url is None and db_path is None:
        database_url = os.environ.get("DATABASE_URL") or os.environ.get("ANOMORI_API_DATABASE_URL")
    if database_url:
        db_target = normalize_database_url(database_url)
    else:
        db_target = str(Path(db_path or os.environ.get("DATABASE_PATH", str(BASE_DIR / "laftel_psp.sqlite3"))).expanduser().resolve())
    public_base_url = public_base_url or os.environ.get("PUBLIC_BASE_URL", "https://localhost:8443")
    development_http = (os.environ.get("DEVELOPMENT_HTTP", "0") == "1") if development_http is None else development_http
    if cors_origins is None:
        raw_origins = os.environ.get("CORS_ORIGINS", "")
        cors_origins = [origin.strip() for origin in raw_origins.split(",") if origin.strip()]
    if "*" in cors_origins:
        raise ValueError("CORS_ORIGINS must list exact origins; wildcard is forbidden")
    web_dist = web_dist or os.environ.get("WEB_DIST", str(BASE_DIR.parent / "web-client" / "dist"))
    media_dir = media_dir or os.environ.get("MEDIA_DIR", str(BASE_DIR / "media"))

    app = FastAPI(title="Laftel-PSP Independent Anime Discovery API", version="1.0.0",
                  description="Fictional test catalog; not affiliated with or using official Laftel APIs.")
    app.state.db_target = db_target
    app.state.database_dialect = "postgresql" if is_postgresql(db_target) else "sqlite"
    app.state.public_base_url = public_base_url
    app.state.development_http = development_http
    app.state.rate_lock = Lock()
    app.state.rate_buckets = {}
    initialize_database(app.state.db_target, BASE_DIR)
    initialize_catalog(app.state.db_target)
    if cors_origins:
        app.add_middleware(CORSMiddleware, allow_origins=cors_origins, allow_credentials=False,
                           allow_methods=["GET", "POST", "DELETE", "OPTIONS"], allow_headers=["Authorization", "Content-Type"])

    @app.middleware("http")
    async def rate_limit(request: Request, call_next):
        if (request.url.path.startswith("/api/v1/auth/") or request.url.path.startswith("/api/v1/me")) and request.url.scheme != "https" and not app.state.development_http:
            return json_response({"detail": "HTTPS is required for authentication and user data"}, 400)
        if request.url.path.startswith("/api/") and request.method == "POST":
            content_type = request.headers.get("content-type", "").split(";", 1)[0].strip().lower()
            if content_type != "application/json":
                return json_response({"detail": "Content-Type must be application/json"}, 415)
        if request.url.path.startswith("/api/"):
            now = time.monotonic()
            ip = request.client.host if request.client else "unknown"
            key = f"{ip}:{request.method}:{request.url.path}"
            limit = 8 if request.url.path in ("/api/v1/auth/login", "/api/v1/auth/register") else 90
            with request.app.state.rate_lock:
                buckets = request.app.state.rate_buckets
                # Prune expired windows and cap memory even under client-IP churn.
                for old_key, old in list(buckets.items()):
                    if now - old[0] >= 60:
                        buckets.pop(old_key, None)
                if len(buckets) > 4096:
                    buckets.clear()
                start, count = buckets.get(key, (now, 0))
                if now - start >= 60:
                    start, count = now, 0
                if count >= limit:
                    return json_response({"detail": "Rate limit exceeded"}, 429)
                buckets[key] = (start, count + 1)
        return await call_next(request)

    def require_json(request: Request) -> None:
        content_type = request.headers.get("content-type", "").split(";", 1)[0].strip().lower()
        if content_type != "application/json":
            raise HTTPException(status_code=415, detail="Content-Type must be application/json")

    def anime_row(db: DatabaseConnection, row: Mapping[str, Any]) -> dict[str, Any]:
        seasons = db.execute("SELECT id,number,title FROM seasons WHERE anime_id=? ORDER BY number", (row["id"],)).fetchall()
        return {"id": row["id"], "title": row["title"], "original_title": row["original_title"],
                "genres": json.loads(row["genres"]) if isinstance(row["genres"], str) else row["genres"],
                "year": row["year"], "type": row["type"],
                "studio": row["studio"], "synopsis": row["synopsis"], "poster_url": row["poster_url"],
                "seasons": [{"id": s["id"], "number": s["number"], "title": s["title"]} for s in seasons],
                "featured": bool(row["featured"])}

    @app.get("/healthz")
    def healthz():
        with db_for(app.state.db_target) as db:
            db.execute("SELECT 1").fetchone()
        return json_response({"status": "ok"})

    @app.get("/api/v1/search")
    @app.get("/api/v1/anime")
    def list_anime(request: Request, q: str | None = Query(default=None, max_length=80),
                   genre: str | None = Query(default=None, max_length=40), year: int | None = Query(default=None, ge=1900, le=2100),
                   type: str | None = Query(default=None, max_length=20), limit: int = Query(default=20, ge=1, le=50),
                   offset: int = Query(default=0, ge=0, le=10000)):
        clauses, params = [], []
        if q and q.strip():
            term = f"%{q.strip()}%"
            clauses.append("(lower(title) LIKE lower(?) OR lower(original_title) LIKE lower(?) OR lower(synopsis) LIKE lower(?) OR lower(studio) LIKE lower(?))")
            params.extend([term] * 4)
        if genre:
            if request.app.state.database_dialect == "postgresql":
                clauses.append("EXISTS (SELECT 1 FROM jsonb_array_elements_text(anime.genres) AS genre(value) WHERE lower(genre.value)=lower(?))")
            else:
                clauses.append("EXISTS (SELECT 1 FROM json_each(anime.genres) WHERE lower(value)=lower(?))")
            params.append(genre.strip())
        if year is not None:
            clauses.append("year=?"); params.append(year)
        if type:
            clauses.append("lower(type)=lower(?)"); params.append(type.strip())
        where = (" WHERE " + " AND ".join(clauses)) if clauses else ""
        with db_for(request.app.state.db_target) as db:
            total = db.execute("SELECT COUNT(*) AS total FROM anime" + where, params).fetchone()["total"]
            rows = db.execute("SELECT * FROM anime" + where + " ORDER BY featured DESC,title LIMIT ? OFFSET ?", [*params, limit, offset]).fetchall()
            return json_response({"items": [anime_row(db, r) for r in rows], "total": total})

    @app.get("/api/v1/anime/{anime_id}")
    def get_anime(anime_id: str, request: Request):
        with db_for(request.app.state.db_target) as db:
            row = db.execute("SELECT * FROM anime WHERE id=?", (anime_id,)).fetchone()
            if row is None: raise HTTPException(status_code=404, detail="Anime not found")
            detail = anime_row(db, row)
            for season in detail["seasons"]:
                season["episodes"] = [dict(ep) for ep in db.execute("SELECT id,number,title,duration,video_url FROM episodes WHERE season_id=? ORDER BY number", (season["id"],)).fetchall()]
            return json_response(detail)

    @app.get("/api/v1/anime/{anime_id}/episodes")
    def list_episodes(anime_id: str, request: Request, season: int | None = Query(default=None, ge=1, le=100)):
        with db_for(request.app.state.db_target) as db:
            if not db.execute("SELECT 1 FROM anime WHERE id=?", (anime_id,)).fetchone(): raise HTTPException(status_code=404, detail="Anime not found")
            sql = "SELECT e.id,e.anime_id,e.number,e.title,e.duration,e.video_url FROM episodes e JOIN seasons s ON e.season_id=s.id WHERE e.anime_id=?"
            args: list[Any] = [anime_id]
            if season is not None: sql += " AND s.number=?"; args.append(season)
            rows = db.execute(sql + " ORDER BY s.number,e.number", args).fetchall()
            return json_response({"items": [dict(r) for r in rows]})

    @app.get("/api/v1/psp/catalog")
    def psp_catalog(request: Request, limit: int = Query(default=20, ge=1, le=50), offset: int = Query(default=0, ge=0, le=10000)):
        with db_for(request.app.state.db_target) as db:
            rows = db.execute("SELECT a.id,a.title,a.original_title,a.genres,a.year,a.type,a.studio,a.synopsis,a.poster_url,e.id AS episode_id,e.title AS episode_title,e.duration,e.video_url FROM anime a JOIN episodes e ON e.id=(SELECT e2.id FROM episodes e2 WHERE e2.anime_id=a.id ORDER BY e2.season_id,e2.number LIMIT 1) ORDER BY a.featured DESC,a.title LIMIT ? OFFSET ?", (limit, offset)).fetchall()
            items = [{"id": r["id"], "title": r["title"], "original_title": r["original_title"], "genre": ", ".join((json.loads(r["genres"]) if isinstance(r["genres"], str) else r["genres"])),
                      "year": r["year"], "type": r["type"], "studio": r["studio"], "synopsis": r["synopsis"],
                      "poster_url": r["poster_url"], "episode_id": r["episode_id"], "episode_title": r["episode_title"],
                      "duration": r["duration"], "video_url": r["video_url"]} for r in rows]
            return json_response({"items": items, "total": db.execute("SELECT COUNT(*) AS total FROM anime").fetchone()["total"]})

    @app.get("/api/v1/categories")
    def categories(request: Request):
        with db_for(request.app.state.db_target) as db:
            values = sorted({g for row in db.execute("SELECT genres FROM anime") for g in (json.loads(row["genres"]) if isinstance(row["genres"], str) else row["genres"])}, key=str.casefold)
        return json_response({"items": [{"id": v.lower().replace(" ", "-"), "name": v} for v in values]})

    @app.post("/api/v1/auth/register")
    def register(body: Credentials, request: Request):
        require_json(request)
        salt, hashed = password_hash(body.password)
        user_id, token, created = str(uuid.uuid4()), new_token(), now_iso()
        with db_for(request.app.state.db_target) as db:
            try:
                db.execute("BEGIN IMMEDIATE")
                db.execute("INSERT INTO users(id,email,password_salt,password_hash,created_at) VALUES(?,?,?,?,?)", (user_id, body.email, salt, hashed, created))
                db.execute("INSERT INTO sessions(token_hash,user_id,scope,created_at,expires_at) VALUES(?,?,?,?,?)", (token_hash(token), user_id, "web", time.time(), time.time()+SESSION_TTL_SECONDS))
                db.execute("COMMIT")
            except DB_INTEGRITY_ERRORS:
                db.execute("ROLLBACK")
                raise HTTPException(status_code=409, detail="Unable to create account with these details")
            except Exception:
                db.execute("ROLLBACK"); raise
        return json_response({"session_token": token, "user": {"id": user_id, "email": body.email, "created_at": created}}, 201)

    @app.post("/api/v1/auth/login")
    def login(body: Credentials, request: Request):
        require_json(request)
        with db_for(request.app.state.db_target) as db:
            row = db.execute("SELECT * FROM users WHERE email=?", (body.email,)).fetchone()
            salt = row["password_salt"] if row else b"\0" * 16
            expected = row["password_hash"] if row else b"\0" * 32
            _, actual = password_hash(body.password, salt)
            if row is None or not hmac.compare_digest(actual, expected):
                raise HTTPException(status_code=401, detail="Invalid email or password")
            token = new_token(); created_ts = time.time()
            db.execute("INSERT INTO sessions(token_hash,user_id,scope,created_at,expires_at) VALUES(?,?,?,?,?)", (token_hash(token), row["id"], "web", created_ts, created_ts+SESSION_TTL_SECONDS))
            return json_response({"session_token": token, "user": user_public(row)})

    @app.post("/api/v1/auth/logout")
    def logout(request: Request, auth: dict[str, Any] = Depends(require_auth)):
        require_json(request)
        with db_for(request.app.state.db_target) as db:
            db.execute("UPDATE sessions SET revoked=? WHERE token_hash=?", (True, auth["token_hash"]))
        return json_response({"status": "logged_out"})

    @app.get("/api/v1/me")
    def me(auth: dict[str, Any] = Depends(require_auth)):
        return json_response({"user": auth["user"], "scope": auth["scope"]})

    @app.post("/api/v1/auth/qr")
    def qr_create(request: Request):
        base = approved_base_url(request)
        qr_id, poll_token, approval_token = str(uuid.uuid4()), new_token(), new_token()
        code = f"{secrets.randbelow(1_000_000):06d}"
        created_ts, expiry = time.time(), time.time()+QR_TTL_SECONDS
        with db_for(request.app.state.db_target) as db:
            db.execute("INSERT INTO qr_requests(id,poll_hash,approval_hash,user_code,status,created_ts,expires_ts) VALUES(?,?,?,?,?,?,?)",
                       (qr_id, token_hash(poll_token), token_hash(approval_token), code, "pending", created_ts, expiry))
        return json_response({"id": qr_id, "poll_token": poll_token, "approval_url": f"{base}/auth/device#{quote(approval_token)}",
                              "user_code": code, "expires_at": now_iso(expiry), "expires_in": QR_TTL_SECONDS}, 201)

    @app.post("/api/v1/auth/qr/inspect")
    def qr_inspect(body: QRInspect, request: Request, auth: dict[str, Any] = Depends(require_web)):
        require_json(request)
        candidate = token_hash(body.approval_token)
        with db_for(request.app.state.db_target) as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT * FROM qr_requests WHERE approval_hash=? FOR UPDATE" if db.dialect == "postgresql" else "SELECT * FROM qr_requests WHERE approval_hash=?", (candidate,)).fetchone()
            if row is None or not hmac.compare_digest(row["approval_hash"], candidate): raise HTTPException(status_code=404, detail="Pairing request not found")
            status = expire_qr(db, row, time.time())
            db.execute("COMMIT")
            return json_response({"id": row["id"], "code": row["user_code"], "status": status, "expires_at": now_iso(row["expires_ts"])})

    @app.post("/api/v1/auth/qr/approve")
    def qr_approve(body: QRDecision, request: Request, auth: dict[str, Any] = Depends(require_web)):
        require_json(request)
        candidate = token_hash(body.approval_token)
        with db_for(request.app.state.db_target) as db:
            db.execute("BEGIN IMMEDIATE")
            try:
                row = db.execute("SELECT * FROM qr_requests WHERE approval_hash=? FOR UPDATE" if db.dialect == "postgresql" else "SELECT * FROM qr_requests WHERE approval_hash=?", (candidate,)).fetchone()
                if row is None or not hmac.compare_digest(row["approval_hash"], candidate): raise HTTPException(status_code=404, detail="Pairing request not found")
                status = expire_qr(db, row, time.time())
                if not hmac.compare_digest(row["user_code"], body.user_code): raise HTTPException(status_code=400, detail="Pairing code does not match")
                if status != "pending": raise HTTPException(status_code=409, detail=f"Pairing request is {status}")
                db.execute("UPDATE qr_requests SET status=?,user_id=? WHERE id=? AND status='pending'", ("approved" if body.approve else "rejected", auth["user_id"], row["id"]))
                db.execute("COMMIT")
            except Exception:
                if db.in_transaction: db.execute("ROLLBACK")
                raise
        return json_response({"status": "approved" if body.approve else "rejected"})

    @app.post("/api/v1/auth/qr/reject")
    def qr_reject(body: QRReject, request: Request, auth: dict[str, Any] = Depends(require_web)):
        require_json(request)
        candidate = token_hash(body.approval_token)
        with db_for(request.app.state.db_target) as db:
            db.execute("BEGIN IMMEDIATE")
            try:
                row = db.execute("SELECT * FROM qr_requests WHERE approval_hash=? FOR UPDATE" if db.dialect == "postgresql" else "SELECT * FROM qr_requests WHERE approval_hash=?", (candidate,)).fetchone()
                if row is None or not hmac.compare_digest(row["approval_hash"], candidate): raise HTTPException(status_code=404, detail="Pairing request not found")
                status = expire_qr(db, row, time.time())
                if not hmac.compare_digest(row["user_code"], body.user_code): raise HTTPException(status_code=400, detail="Pairing code does not match")
                if status != "pending": raise HTTPException(status_code=409, detail=f"Pairing request is {status}")
                db.execute("UPDATE qr_requests SET status='rejected',user_id=? WHERE id=?", (auth["user_id"], row["id"]))
                db.execute("COMMIT")
            except Exception:
                if db.in_transaction: db.execute("ROLLBACK")
                raise
        return json_response({"status": "rejected"})

    @app.get("/api/v1/auth/qr/status")
    def qr_status(request: Request, id: str = Query(min_length=1, max_length=64), poll_token: str = Query(min_length=20, max_length=128)):
        candidate = token_hash(poll_token)
        with db_for(request.app.state.db_target) as db:
            db.execute("BEGIN IMMEDIATE")
            try:
                row = db.execute("SELECT * FROM qr_requests WHERE id=? FOR UPDATE" if db.dialect == "postgresql" else "SELECT * FROM qr_requests WHERE id=?", (id,)).fetchone()
                if row is None or not hmac.compare_digest(row["poll_hash"], candidate): raise HTTPException(status_code=404, detail="Pairing request not found")
                status = expire_qr(db, row, time.time())
                result: dict[str, Any] = {"status": status}
                if status == "approved":
                    token = new_token(); issued = time.time(); device_id = str(uuid.uuid4())
                    db.execute("INSERT INTO sessions(token_hash,user_id,scope,created_at,expires_at) VALUES(?,?,?,?,?)",
                               (token_hash(token), row["user_id"], "psp", issued, issued+SESSION_TTL_SECONDS))
                    db.execute("INSERT INTO devices(id,user_id,label,created_at,session_hash) VALUES(?,?,?,?,?)",
                               (device_id, row["user_id"], "PSP homebrew", now_iso(issued), token_hash(token)))
                    db.execute("UPDATE qr_requests SET status='consumed' WHERE id=? AND status='approved'", (id,))
                    result = {"status": "consumed", "session_token": token}
                db.execute("COMMIT")
                return json_response(result)
            except Exception:
                if db.in_transaction: db.execute("ROLLBACK")
                raise

    @app.post("/api/v1/auth/qr/cancel")
    def qr_cancel(request: Request, id: str = Query(min_length=1, max_length=64), poll_token: str = Query(min_length=20, max_length=128)):
        require_json(request)
        candidate = token_hash(poll_token)
        with db_for(request.app.state.db_target) as db:
            db.execute("BEGIN IMMEDIATE")
            try:
                row = db.execute("SELECT * FROM qr_requests WHERE id=? FOR UPDATE" if db.dialect == "postgresql" else "SELECT * FROM qr_requests WHERE id=?", (id,)).fetchone()
                if row is None or not hmac.compare_digest(row["poll_hash"], candidate): raise HTTPException(status_code=404, detail="Pairing request not found")
                status = expire_qr(db, row, time.time())
                if status not in ("pending", "approved"): raise HTTPException(status_code=409, detail=f"Pairing request is {status}")
                db.execute("UPDATE qr_requests SET status='cancelled' WHERE id=?", (id,))
                db.execute("COMMIT")
            except Exception:
                if db.in_transaction: db.execute("ROLLBACK")
                raise
        return json_response({"status": "cancelled"})

    @app.post("/api/v1/me/favorites")
    def add_favorite(body: FavoriteBody, request: Request, auth: dict[str, Any] = Depends(require_auth)):
        require_json(request)
        with db_for(request.app.state.db_target) as db:
            if not db.execute("SELECT 1 FROM anime WHERE id=?", (body.anime_id,)).fetchone(): raise HTTPException(status_code=404, detail="Anime not found")
            db.execute("INSERT OR IGNORE INTO favorites(user_id,anime_id,created_at) VALUES(?,?,?)", (auth["user_id"], body.anime_id, now_iso()))
        return json_response({"anime_id": body.anime_id, "favorited": True}, 201)

    @app.get("/api/v1/me/favorites")
    def get_favorites(request: Request, auth: dict[str, Any] = Depends(require_auth)):
        with db_for(request.app.state.db_target) as db:
            rows = db.execute("SELECT a.* FROM favorites f JOIN anime a ON a.id=f.anime_id WHERE f.user_id=? ORDER BY f.created_at DESC", (auth["user_id"],)).fetchall()
            return json_response({"items": [anime_row(db, row) for row in rows]})

    @app.delete("/api/v1/me/favorites/{anime_id}")
    def delete_favorite(anime_id: str, request: Request, auth: dict[str, Any] = Depends(require_auth)):
        with db_for(request.app.state.db_target) as db:
            cur = db.execute("DELETE FROM favorites WHERE user_id=? AND anime_id=?", (auth["user_id"], anime_id))
        if not cur.rowcount: raise HTTPException(status_code=404, detail="Favorite not found")
        return json_response({"anime_id": anime_id, "favorited": False})

    @app.post("/api/v1/me/history")
    def add_history(body: HistoryBody, request: Request, auth: dict[str, Any] = Depends(require_auth)):
        require_json(request)
        with db_for(request.app.state.db_target) as db:
            if not db.execute("SELECT 1 FROM episodes WHERE id=? AND anime_id=?", (body.episode_id, body.anime_id)).fetchone(): raise HTTPException(status_code=404, detail="Episode not found for anime")
            updated = now_iso()
            db.execute("INSERT INTO history(user_id,anime_id,episode_id,position,duration,updated_at) VALUES(?,?,?,?,?,?) ON CONFLICT(user_id,episode_id) DO UPDATE SET anime_id=excluded.anime_id,position=excluded.position,duration=excluded.duration,updated_at=excluded.updated_at",
                       (auth["user_id"], body.anime_id, body.episode_id, body.position, body.duration, updated))
        return json_response({"anime_id": body.anime_id, "episode_id": body.episode_id, "position": body.position, "duration": body.duration, "updated_at": updated})

    @app.get("/api/v1/me/history")
    def get_history(request: Request, auth: dict[str, Any] = Depends(require_auth)):
        with db_for(request.app.state.db_target) as db:
            rows = db.execute("SELECT h.anime_id,h.episode_id,h.position,h.duration,h.updated_at,a.title AS anime_title,e.title AS episode_title FROM history h JOIN anime a ON a.id=h.anime_id JOIN episodes e ON e.id=h.episode_id WHERE h.user_id=? ORDER BY h.updated_at DESC", (auth["user_id"],)).fetchall()
        return json_response({"items": [dict(r) for r in rows]})

    @app.delete("/api/v1/me/history/{episode_id}")
    def delete_history(episode_id: str, request: Request, auth: dict[str, Any] = Depends(require_auth)):
        with db_for(request.app.state.db_target) as db:
            cur = db.execute("DELETE FROM history WHERE user_id=? AND episode_id=?", (auth["user_id"], episode_id))
        if not cur.rowcount: raise HTTPException(status_code=404, detail="History item not found")
        return json_response({"episode_id": episode_id, "deleted": True})

    @app.get("/api/v1/me/devices")
    def get_devices(request: Request, auth: dict[str, Any] = Depends(require_web)):
        with db_for(request.app.state.db_target) as db:
            rows = db.execute("SELECT id,label,created_at FROM devices WHERE user_id=? ORDER BY created_at DESC", (auth["user_id"],)).fetchall()
        return json_response({"items": [dict(r) for r in rows]})

    @app.delete("/api/v1/me/devices/{device_id}")
    def delete_device(device_id: str, request: Request, auth: dict[str, Any] = Depends(require_web)):
        with db_for(request.app.state.db_target) as db:
            db.execute("BEGIN IMMEDIATE")
            row = db.execute("SELECT session_hash FROM devices WHERE id=? AND user_id=? FOR UPDATE" if db.dialect == "postgresql" else "SELECT session_hash FROM devices WHERE id=? AND user_id=?", (device_id, auth["user_id"])).fetchone()
            if not row:
                db.execute("ROLLBACK"); raise HTTPException(status_code=404, detail="Device not found")
            if row["session_hash"]: db.execute("UPDATE sessions SET revoked=? WHERE token_hash=?", (True, row["session_hash"]))
            db.execute("DELETE FROM devices WHERE id=? AND user_id=?", (device_id, auth["user_id"]))
            db.execute("COMMIT")
        return json_response({"id": device_id, "deleted": True})

    @app.get("/auth/device", response_class=HTMLResponse)
    def device_page():
        index = Path(web_dist) / "index.html"
        if index.is_file(): return HTMLResponse(index.read_text(encoding="utf-8"))
        return HTMLResponse("<!doctype html><html><meta charset='utf-8'><title>Device approval</title><body><h1>Device approval</h1><p>Configure WEB_DIST to serve the web approval client.</p></body></html>")

    media_path = Path(media_dir)
    if media_path.is_dir():
        app.mount("/media", StaticFiles(directory=str(media_path), check_dir=True), name="media")
    else:
        @app.get("/media/{asset_path:path}")
        def missing_media(asset_path: str):
            raise HTTPException(status_code=404, detail="Media file not found")

    web_path = Path(web_dist)
    if web_path.is_dir():
        app.mount("/", StaticFiles(directory=str(web_path), html=True, check_dir=True), name="web")

    return app


app = create_app()
