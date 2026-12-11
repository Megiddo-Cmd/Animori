import os
import uuid
from urllib.parse import parse_qsl, urlencode, urlsplit, urlunsplit

import psycopg
import pytest
from fastapi.testclient import TestClient
from psycopg import sql

from app import create_app
from database import close_database_pool


@pytest.fixture
def postgres_client():
    base_url = os.environ.get("ANIMORI_TEST_DATABASE_URL")
    if not base_url:
        pytest.skip("Set ANIMORI_TEST_DATABASE_URL to an isolated PostgreSQL test database")
    schema = "animori_test_" + uuid.uuid4().hex
    with psycopg.connect(base_url, autocommit=True) as conn:
        conn.execute(sql.SQL("CREATE SCHEMA {}").format(sql.Identifier(schema)))
    parts = urlsplit(base_url)
    query = dict(parse_qsl(parts.query, keep_blank_values=True))
    query["options"] = f"-c search_path={schema}"
    encoded_query = urlencode(query).replace("+", "%20")
    scoped_url = urlunsplit((parts.scheme, parts.netloc, parts.path, encoded_query, parts.fragment))
    try:
        app = create_app(database_url=scoped_url, public_base_url="https://web.example", cors_origins=[])
        with TestClient(app, base_url="https://testserver") as client:
            yield client
    finally:
        close_database_pool(scoped_url)
        with psycopg.connect(base_url, autocommit=True) as conn:
            conn.execute(sql.SQL("DROP SCHEMA {} CASCADE").format(sql.Identifier(schema)))


def _auth(token):
    return {"Authorization": f"Bearer {token}"}


def test_postgres_catalog_auth_favorites_and_history(postgres_client):
    client = postgres_client
    assert client.get("/api/v1/anime", params={"genre": "fantasy"}).json()["total"] >= 1
    assert client.get("/api/v1/search", params={"q": "LANTERN"}).json()["total"] == 1
    assert client.get("/api/v1/categories").status_code == 200
    email = f"{uuid.uuid4().hex}@example.test"
    registered = client.post("/api/v1/auth/register", json={"email": email.upper(), "password": "correct horse battery staple"})
    assert registered.status_code == 201, registered.text
    token = registered.json()["session_token"]
    assert client.post("/api/v1/auth/register", json={"email": email, "password": "another valid password"}).status_code == 409
    assert client.post("/api/v1/me/favorites", headers=_auth(token), json={"anime_id": "a001"}).status_code == 201
    assert client.get("/api/v1/me/favorites", headers=_auth(token)).json()["items"][0]["id"] == "a001"
    history = {"anime_id": "a001", "episode_id": "a001-s01-e01", "position": 75, "duration": 120}
    assert client.post("/api/v1/me/history", headers=_auth(token), json=history).status_code == 200
    assert client.get("/api/v1/me/history", headers=_auth(token)).json()["items"][0]["position"] == 75


def test_postgres_qr_token_is_issued_only_once_under_concurrent_polling(postgres_client):
    from concurrent.futures import ThreadPoolExecutor

    client = postgres_client
    login = client.post("/api/v1/auth/register", json={"email": f"{uuid.uuid4().hex}@example.test", "password": "correct horse battery staple"})
    assert login.status_code == 201, login.text
    qr = client.post("/api/v1/auth/qr", json={}).json()
    approval = qr["approval_url"].split("#", 1)[1]
    assert client.post("/api/v1/auth/qr/approve", headers=_auth(login.json()["session_token"]), json={
        "approval_token": approval, "approve": True, "user_code": qr["user_code"]
    }).status_code == 200

    def poll_once():
        with TestClient(client.app, base_url="https://testserver") as concurrent_client:
            return concurrent_client.get("/api/v1/auth/qr/status", params={"id": qr["id"], "poll_token": qr["poll_token"]}).json()

    with ThreadPoolExecutor(max_workers=2) as workers:
        responses = list(workers.map(lambda _: poll_once(), range(2)))
    assert sum("session_token" in result for result in responses) == 1
    assert [result["status"] for result in responses].count("consumed") == 2
