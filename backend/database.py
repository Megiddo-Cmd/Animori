from __future__ import annotations

import hashlib
import os
import re
import sqlite3
from contextlib import contextmanager
from pathlib import Path
from threading import Lock
from typing import Any, Iterator
from urllib.parse import urlsplit

import psycopg
from psycopg.rows import dict_row
from psycopg.types.json import Jsonb
from psycopg_pool import ConnectionPool


_DB_POOLS: dict[str, ConnectionPool] = {}
_POOL_LOCK = Lock()
DB_INTEGRITY_ERRORS = (sqlite3.IntegrityError, psycopg.IntegrityError)


def normalize_database_url(value: str) -> str:
    """Validate and normalize a PostgreSQL URL without logging its credentials."""
    value = value.strip()
    if value.startswith("postgres://"):
        value = "postgresql://" + value[len("postgres://"):]
    parsed = urlsplit(value)
    if parsed.scheme != "postgresql" or not parsed.hostname or not parsed.path.strip("/"):
        raise ValueError("DATABASE_URL must be a PostgreSQL URL with a host and database name")
    return value


def is_postgresql(target: str) -> bool:
    return target.startswith(("postgres://", "postgresql://"))


class DatabaseConnection:
    """Small DB-API adapter that keeps the existing SQLite SQL API portable."""

    def __init__(self, connection: Any, dialect: str):
        self.raw = connection
        self.dialect = dialect

    @property
    def in_transaction(self) -> bool:
        if self.dialect == "sqlite":
            return self.raw.in_transaction
        return self.raw.info.transaction_status != psycopg.pq.TransactionStatus.IDLE

    def json_value(self, value: Any) -> Any:
        if self.dialect == "postgresql":
            return Jsonb(value)
        import json
        return json.dumps(value, ensure_ascii=False)

    def execute(self, sql: str, params: Any = ()):
        if self.dialect == "sqlite":
            return self.raw.execute(sql, params)

        sql = sql.strip()
        if re.fullmatch(r"BEGIN\s+IMMEDIATE", sql, flags=re.IGNORECASE):
            sql = "BEGIN"
        if re.match(r"^INSERT\s+OR\s+IGNORE\s+INTO\b", sql, flags=re.IGNORECASE):
            sql = re.sub(r"^INSERT\s+OR\s+IGNORE\s+INTO\b", "INSERT INTO", sql, count=1, flags=re.IGNORECASE)
            if not re.search(r"\bON\s+CONFLICT\b", sql, flags=re.IGNORECASE):
                sql = sql.rstrip().rstrip(";") + " ON CONFLICT DO NOTHING"
        sql = sql.replace("?", "%s")
        return self.raw.execute(sql, params)


def connect_sqlite(db_path: str) -> sqlite3.Connection:
    conn = sqlite3.connect(db_path, timeout=5, isolation_level=None)
    conn.row_factory = sqlite3.Row
    conn.execute("PRAGMA foreign_keys=ON")
    conn.execute("PRAGMA busy_timeout=5000")
    return conn


def _postgres_pool(database_url: str) -> ConnectionPool:
    with _POOL_LOCK:
        pool = _DB_POOLS.get(database_url)
        if pool is None:
            try:
                max_size = int(os.environ.get("DATABASE_POOL_MAX_SIZE", "3"))
            except ValueError as exc:
                raise ValueError("DATABASE_POOL_MAX_SIZE must be an integer") from exc
            if not 1 <= max_size <= 20:
                raise ValueError("DATABASE_POOL_MAX_SIZE must be between 1 and 20")
            pool = ConnectionPool(
                conninfo=database_url,
                min_size=0,
                max_size=max_size,
                timeout=5,
                kwargs={"autocommit": True, "row_factory": dict_row, "prepare_threshold": None},
                name="animori-postgresql",
                open=True,
            )
            _DB_POOLS[database_url] = pool
        return pool


@contextmanager
def db_for(target: str) -> Iterator[DatabaseConnection]:
    if is_postgresql(target):
        pool = _postgres_pool(target)
        with pool.connection(timeout=5) as raw:
            yield DatabaseConnection(raw, "postgresql")
        return

    conn = connect_sqlite(target)
    try:
        yield DatabaseConnection(conn, "sqlite")
    finally:
        conn.close()


def _apply_postgresql_migrations(db: DatabaseConnection, project_dir: Path) -> None:
    db.execute(
        "CREATE TABLE IF NOT EXISTS animori_schema_migrations ("
        "version TEXT PRIMARY KEY, checksum TEXT NOT NULL, applied_at TIMESTAMPTZ NOT NULL DEFAULT now())"
    )
    db.execute("BEGIN")
    try:
        # Serialize cold starts so two serverless instances cannot apply the same migration.
        db.execute("SELECT pg_advisory_xact_lock(?)", (82443019212838115,))
        rows = db.execute("SELECT version,checksum FROM animori_schema_migrations").fetchall()
        applied = {row["version"]: row["checksum"] for row in rows}
        migrations = sorted((project_dir / "migrations").glob("[0-9][0-9][0-9]_*.sql"))
        if not migrations:
            raise RuntimeError("No PostgreSQL migrations are present")
        for migration in migrations:
            version = migration.name.split("_", 1)[0]
            source = migration.read_text(encoding="utf-8")
            checksum = hashlib.sha256(source.encode("utf-8")).hexdigest()
            if version in applied:
                if applied[version] != checksum:
                    raise RuntimeError(f"Applied PostgreSQL migration {version} was modified")
                continue
            for statement in source.split(";"):
                if statement.strip():
                    db.execute(statement)
            db.execute(
                "INSERT INTO animori_schema_migrations(version,checksum) VALUES(?,?)",
                (version, checksum),
            )
        db.execute("COMMIT")
    except Exception:
        if db.in_transaction:
            db.execute("ROLLBACK")
        raise


def initialize_database(target: str, project_dir: Path) -> None:
    if is_postgresql(target):
        with db_for(target) as db:
            _apply_postgresql_migrations(db, project_dir)
        return

    Path(target).expanduser().resolve().parent.mkdir(parents=True, exist_ok=True)
    with db_for(target) as db:
        db.execute("PRAGMA journal_mode=WAL")
        db.raw.executescript((project_dir / "schema.sql").read_text(encoding="utf-8"))


def close_database_pool(target: str) -> None:
    """Close a pool; used by isolated integration tests and process shutdown hooks."""
    with _POOL_LOCK:
        pool = _DB_POOLS.pop(target, None)
    if pool is not None:
        pool.close()
