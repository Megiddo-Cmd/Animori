import sqlite3
import time
import pytest
from fastapi.testclient import TestClient

import app as app_module
from app import create_app


@pytest.fixture
def client(tmp_path):
    db_path = tmp_path / "isolated.sqlite3"
    app = create_app(db_path=str(db_path), public_base_url="https://test.example", cors_origins=[])
    with TestClient(app, base_url="https://testserver") as test_client:
        test_client.db_path = db_path
        yield test_client


def register(client, email="a@example.test", password="correct horse battery staple"):
    response = client.post("/api/v1/auth/register", json={"email": email, "password": password})
    assert response.status_code == 201, response.text
    data = response.json()
    return data["session_token"], data["user"]


def auth(token):
    return {"Authorization": f"Bearer {token}"}


def test_prefixed_neon_database_url_is_used_when_database_url_unset(monkeypatch):
    neon_url = "postgresql://neon:pass@example.test/neon?sslmode=require"
    monkeypatch.delenv("DATABASE_URL", raising=False)
    monkeypatch.setenv("ANOMORI_API_DATABASE_URL", neon_url)
    monkeypatch.setattr(app_module, "initialize_database", lambda *_: None)
    monkeypatch.setattr(app_module, "initialize_catalog", lambda *_: None)

    configured = create_app(cors_origins=[])

    assert configured.state.db_target == neon_url


def create_qr(client):
    response = client.post("/api/v1/auth/qr", json={})
    assert response.status_code == 201, response.text
    return response.json()


def approve_qr(client, web_token, qr, code=None, approve=True):
    return client.post("/api/v1/auth/qr/approve", headers=auth(web_token), json={
        "approval_token": qr["approval_url"].split("#", 1)[1],
        "approve": approve,
        "user_code": code if code is not None else qr["user_code"],
    })


def poll(client, qr, token=None):
    return client.get("/api/v1/auth/qr/status", params={"id": qr["id"], "poll_token": token or qr["poll_token"]})


def test_catalog_categories_and_response_limits(client):
    response = client.get("/api/v1/anime")
    assert response.status_code == 200
    body = response.json()
    assert body["total"] >= 8
    assert {"id", "title", "original_title", "genres", "year", "type", "studio", "synopsis", "poster_url", "seasons", "featured"} <= set(body["items"][0])
    assert int(response.headers["X-Response-Bytes"]) <= 65536
    assert client.get("/api/v1/anime", params={"genre": "Fantasy", "year": 2023, "type": "TV"}).json()["total"] >= 1
    detail = client.get("/api/v1/anime/a001").json()
    assert detail["seasons"] and detail["seasons"][0]["episodes"]
    assert client.get("/api/v1/anime/a001/episodes").json()["items"][0]["video_url"] == "/media/test.amv"
    catalog = client.get("/api/v1/psp/catalog").json()
    assert catalog["items"] and set(catalog["items"][0]) == {"id", "title", "original_title", "genre", "year", "type", "studio", "synopsis", "poster_url", "episode_id", "episode_title", "duration", "video_url"}
    assert client.get("/api/v1/categories").json()["items"]
    assert client.get("/healthz").json() == {"status": "ok"}


def test_filters_pagination_and_unknown_anime(client):
    assert client.get("/api/v1/anime", params={"q": "lantern"}).json()["total"] == 1
    first = client.get("/api/v1/anime", params={"limit": 1}).json()
    assert len(first["items"]) == 1 and first["total"] >= 8
    assert client.get("/api/v1/anime/nope").status_code == 404


def test_password_storage_login_logout_and_duplicate_registration(client):
    token, user = register(client)
    db = sqlite3.connect(client.db_path)
    salt, hashed = db.execute("SELECT password_salt,password_hash FROM users WHERE id=?", (user["id"],)).fetchone()
    assert len(salt) == 16 and len(hashed) == 32 and b"correct horse" not in hashed
    db.close()
    login = client.post("/api/v1/auth/login", json={"email": "A@example.test", "password": "correct horse battery staple"})
    assert login.status_code == 200 and login.json()["user"]["id"] == user["id"]
    assert client.post("/api/v1/auth/login", json={"email": "a@example.test", "password": "wrong password"}).status_code == 401
    assert client.post("/api/v1/auth/register", json={"email": "a@example.test", "password": "another valid password"}).status_code == 409
    assert client.post("/api/v1/auth/logout", headers=auth(token), json={}).status_code == 200
    assert client.get("/api/v1/me", headers=auth(token)).status_code == 401


def test_web_only_device_management_and_cross_user_delete(client):
    web_a, user_a = register(client)
    web_b, user_b = register(client, "b@example.test")
    qr = create_qr(client)
    assert approve_qr(client, web_a, qr).status_code == 200
    psp = poll(client, qr).json()["session_token"]
    devices_a = client.get("/api/v1/me/devices", headers=auth(web_a)).json()["items"]
    assert len(devices_a) == 1
    device_id = devices_a[0]["id"]
    assert client.get("/api/v1/me/devices", headers=auth(psp)).status_code == 403
    assert client.delete(f"/api/v1/me/devices/{device_id}", headers=auth(web_b)).status_code == 404
    assert client.delete(f"/api/v1/me/devices/{device_id}", headers=auth(web_a)).status_code == 200
    assert client.get("/api/v1/me", headers=auth(psp)).status_code == 401


def test_qr_approval_is_separate_from_poll_secret_and_one_time(client):
    web_token, _ = register(client)
    qr = create_qr(client)
    approval = qr["approval_url"].split("#", 1)[1]
    assert qr["poll_token"] not in qr["approval_url"]
    assert client.post("/api/v1/auth/qr/inspect", json={"approval_token": approval}).status_code == 401
    inspect = client.post("/api/v1/auth/qr/inspect", headers=auth(web_token), json={"approval_token": approval})
    assert inspect.status_code == 200 and inspect.json()["status"] == "pending"
    assert inspect.json()["code"] == qr["user_code"]
    assert approve_qr(client, web_token, qr).status_code == 200
    first = poll(client, qr)
    assert first.status_code == 200 and first.json()["status"] == "consumed"
    psp_token = first.json()["session_token"]
    assert client.get("/api/v1/me", headers=auth(psp_token)).json()["scope"] == "psp"
    second = poll(client, qr)
    assert second.status_code == 200 and second.json() == {"status": "consumed"}
    assert "session_token" not in second.json()


def test_qr_poll_secret_wrong_secret_and_missing_auth(client):
    web_token, _ = register(client)
    qr = create_qr(client)
    assert poll(client, qr, "x" * 43).status_code == 404
    assert approve_qr(client, None, qr).status_code == 401
    assert approve_qr(client, web_token, qr).status_code == 200


def test_qr_wrong_code_does_not_approve(client):
    web_token, _ = register(client)
    qr = create_qr(client)
    response = approve_qr(client, web_token, qr, code="000000" if qr["user_code"] != "000000" else "000001")
    assert response.status_code == 400
    assert poll(client, qr).json() == {"status": "pending"}


def test_qr_expiry_cancel_and_rejection(client):
    web_token, _ = register(client)
    expired = create_qr(client)
    with sqlite3.connect(client.db_path) as db:
        db.execute("UPDATE qr_requests SET expires_ts=? WHERE id=?", (time.time()-1, expired["id"]))
    assert poll(client, expired).json() == {"status": "expired"}

    cancelled = create_qr(client)
    assert client.post("/api/v1/auth/qr/cancel", params={"id": cancelled["id"], "poll_token": cancelled["poll_token"]}, json={}).json() == {"status": "cancelled"}
    assert poll(client, cancelled).json() == {"status": "cancelled"}

    rejected = create_qr(client)
    response = client.post("/api/v1/auth/qr/reject", headers=auth(web_token), json={"approval_token": rejected["approval_url"].split("#", 1)[1], "user_code": rejected["user_code"]})
    assert response.status_code == 200 and poll(client, rejected).json() == {"status": "rejected"}
    assert approve_qr(client, web_token, rejected).status_code == 409


def test_qr_approved_but_unpolled_expires_without_session(client):
    web_token, _ = register(client)
    qr = create_qr(client)
    assert approve_qr(client, web_token, qr).status_code == 200
    with sqlite3.connect(client.db_path) as db:
        db.execute("UPDATE qr_requests SET expires_ts=? WHERE id=?", (time.time()-1, qr["id"]))
    assert poll(client, qr).json() == {"status": "expired"}


def test_qr_cannot_be_reapproved_for_another_account(client):
    web_a, _ = register(client)
    web_b, _ = register(client, "b@example.test")
    qr = create_qr(client)
    assert approve_qr(client, web_a, qr).status_code == 200
    assert approve_qr(client, web_b, qr).status_code == 409
    assert poll(client, qr).json()["status"] == "consumed"


def test_favorites_history_and_user_isolation_for_web_and_psp(client):
    web_a, _ = register(client)
    web_b, _ = register(client, "b@example.test")
    qr = create_qr(client)
    assert approve_qr(client, web_a, qr).status_code == 200
    psp = poll(client, qr).json()["session_token"]
    assert client.post("/api/v1/me/favorites", headers=auth(psp), json={"anime_id": "a001"}).status_code == 201
    assert client.get("/api/v1/me/favorites", headers=auth(psp)).json()["items"][0]["id"] == "a001"
    assert client.get("/api/v1/me/favorites", headers=auth(web_b)).json()["items"] == []
    assert client.post("/api/v1/me/favorites", headers=auth(web_a), json={"anime_id": "missing"}).status_code == 404
    assert client.delete("/api/v1/me/favorites/a001", headers=auth(psp)).status_code == 200
    assert client.delete("/api/v1/me/favorites/a001", headers=auth(psp)).status_code == 404

    history = {"anime_id": "a001", "episode_id": "a001-s01-e01", "position": 120, "duration": 1320}
    assert client.post("/api/v1/me/history", headers=auth(psp), json=history).status_code == 200
    assert client.get("/api/v1/me/history", headers=auth(psp)).json()["items"][0]["position"] == 120
    assert client.get("/api/v1/me/history", headers=auth(web_b)).json()["items"] == []
    assert client.post("/api/v1/me/history", headers=auth(psp), json={**history, "episode_id": "wrong"}).status_code == 404
    assert client.delete("/api/v1/me/history/a001-s01-e01", headers=auth(psp)).status_code == 200
    assert client.delete("/api/v1/me/history/a001-s01-e01", headers=auth(psp)).status_code == 404


def test_psp_scope_cannot_approve_or_manage_devices(client):
    web, _ = register(client)
    qr = create_qr(client)
    assert approve_qr(client, web, qr).status_code == 200
    psp = poll(client, qr).json()["session_token"]
    next_qr = create_qr(client)
    assert approve_qr(client, psp, next_qr).status_code == 403
    assert client.get("/api/v1/me/devices", headers=auth(psp)).status_code == 403


def test_http_approval_url_requires_explicit_loopback_development(client, tmp_path):
    app = create_app(db_path=str(tmp_path / "http.sqlite"), public_base_url="http://localhost:8000", cors_origins=[])
    test = TestClient(app, base_url="https://testserver")
    assert test.post("/api/v1/auth/qr", json={}).status_code == 503
    app_dev = create_app(db_path=str(tmp_path / "http-dev.sqlite"), public_base_url="http://localhost:8000", development_http=True, cors_origins=[])
    assert TestClient(app_dev, base_url="http://localhost").post("/api/v1/auth/qr", json={}).status_code == 201


def test_cors_wildcard_forbidden(tmp_path):
    with pytest.raises(ValueError, match="wildcard"):
        create_app(db_path=str(tmp_path / "cors.sqlite"), cors_origins=["*"])


def test_non_json_post_rejected(client):
    response = client.post("/api/v1/auth/qr/cancel", params={"id": "x", "poll_token": "y"}, content=b"not json", headers={"Content-Type": "text/plain"})
    assert response.status_code == 415


def test_configured_web_dist_serves_assets_and_device_page(tmp_path):
    dist = tmp_path / "dist"
    (dist / "assets").mkdir(parents=True)
    (dist / "index.html").write_text("<html>web-client</html>", encoding="utf-8")
    (dist / "assets" / "app.js").write_text("console.log('ready')", encoding="utf-8")
    app = create_app(db_path=str(tmp_path / "web.sqlite"), web_dist=str(dist), cors_origins=[])
    test_client = TestClient(app, base_url="https://testserver")
    assert test_client.get("/").text == "<html>web-client</html>"
    assert test_client.get("/auth/device").text == "<html>web-client</html>"
    assert "ready" in test_client.get("/assets/app.js").text
