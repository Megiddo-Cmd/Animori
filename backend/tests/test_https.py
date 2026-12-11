from fastapi.testclient import TestClient
from app import create_app


def test_http_authentication_is_rejected(tmp_path):
    app = create_app(str(tmp_path / 'https.sqlite3'), public_base_url='https://example.org')
    with TestClient(app, base_url='http://localhost') as client:
        assert client.post('/api/v1/auth/qr', json={}).status_code == 400
        assert client.post('/api/v1/auth/register', json={'email':'test@example.org','password':'valid-password-123'}).status_code == 400
        assert client.get('/api/v1/me').status_code == 400
        assert client.get('/healthz').status_code == 200


def test_search_endpoint_and_secondary_genre(tmp_path):
    app = create_app(str(tmp_path / 'search.sqlite3'))
    with TestClient(app, base_url='https://example.org') as client:
        result = client.get('/api/v1/search', params={'q':'Sky','genre':'Fantasy','year':2023,'type':'TV'})
        assert result.status_code == 200
        assert result.json()['items'][0]['id'] == 'a001'
        catalog = client.get('/api/v1/psp/catalog').json()
        assert 'Fantasy' in next(a['genre'] for a in catalog['items'] if a['id']=='a001')
