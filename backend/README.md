# Animori API 백엔드

FastAPI 기반 API는 로컬 개발에서 SQLite를, 배포 환경에서는 `DATABASE_URL`로 지정한 PostgreSQL을 사용합니다. 샘플 카탈로그는 가상 작품이며 공식 Laftel API를 호출하거나 제휴를 주장하지 않습니다.

## 로컬 실행

```bash
cd backend
python3 -m venv .venv
. .venv/bin/activate
pip install -r requirements.txt
uvicorn app:app --host 127.0.0.1 --port 8000 --no-access-log
```

`DATABASE_URL`이 비어 있으면 `DATABASE_PATH`의 SQLite 파일을 사용합니다. 테스트는 격리된 임시 SQLite DB를 사용합니다.

```bash
cd backend
pytest -q
```

`--no-access-log`는 QR 폴링 자격 증명이 URL 쿼리에 나타날 수 있어 권장합니다. 로그인·계정 API는 HTTPS로 제공해야 합니다. PSP 실기기 통합 여부는 검증하지 않았습니다.

## PostgreSQL 연결

Vercel Marketplace에서 Neon 또는 PostgreSQL 공급자를 연결하고, 공급자가 발급한 **pooled/transaction-pooling** 접속 URL을 API 프로젝트의 `DATABASE_URL` 환경 변수로 등록합니다. Vercel Neon 연결이 프로젝트 접두사를 붙이는 경우 `ANOMORI_API_DATABASE_URL`도 읽습니다. URL은 빌드 설정이 아닌 런타임 설정으로 두고, 공급자 URL에 `sslmode=require`가 포함되는지 확인합니다. 비밀번호를 코드, `.env.example`, Git 커밋 또는 프런트엔드 `VITE_*` 변수에 넣지 마세요.

시작할 때 `migrations/NNN_*.sql`을 순서대로 적용합니다. 적용 버전과 SHA-256 체크섬은 `animori_schema_migrations`에 기록됩니다. 이미 적용한 마이그레이션은 수정하지 말고 다음 번호의 파일을 추가하세요. 첫 PostgreSQL 연결 계정에는 테이블·인덱스 생성 권한이 필요합니다. 서버리스 인스턴스별 연결 풀은 기본 최대 3개이며 `DATABASE_POOL_MAX_SIZE`로 조정할 수 있습니다.

Vercel에는 백엔드 프로젝트의 Root Directory를 `backend`로, FastAPI 진입점을 `app.py`로 설정합니다. 런타임 환경 변수에는 다음을 넣습니다.

- `DATABASE_URL` 또는 `ANOMORI_API_DATABASE_URL`: PostgreSQL 공급자의 pooled URL
- `PUBLIC_BASE_URL`: QR 승인 페이지를 제공하는 웹사이트의 HTTPS 주소
- `CORS_ORIGINS`: 그 웹사이트 origin의 정확한 목록(쉼표 구분)
- 선택 설정 `DATABASE_POOL_MAX_SIZE`: 인스턴스별 DB 연결 최대 수(기본값 `3`)

DB URL이나 비밀번호를 설정에 복사하지 않고 Vercel 대시보드의 보호된 Environment Variables 입력란에 등록하세요. 개발·Preview·Production 변수 범위를 필요한 환경으로 제한합니다. Neon 프로젝트를 만들거나 유료 플랜을 선택하기 전에 요금·한도를 확인하세요.

## 웹 클라이언트 API 주소

로컬 개발은 Vite가 `/api/v1`을 `127.0.0.1:8000`으로 프록시합니다. 프런트엔드와 API를 별도 Vercel 프로젝트로 배포할 때 웹 프로젝트의 빌드 환경 변수 `VITE_API_BASE_URL`에 API origin(예: `https://animori-api.vercel.app`)을 설정합니다. API 서버의 `CORS_ORIGINS`에는 웹사이트 origin을 별도로 등록해야 합니다. 변경된 프런트 빌드 변수는 새 배포에 반영됩니다.

## 환경 변수와 보안

- `DATABASE_URL` 또는 `ANOMORI_API_DATABASE_URL`: 설정되면 PostgreSQL을 선택합니다. 둘 다 비우면 SQLite를 사용합니다.
- `DATABASE_PATH`: SQLite 파일 경로(기본 `backend/laftel_psp.sqlite3`).
- `DATABASE_POOL_MAX_SIZE`: 서버리스 인스턴스별 PostgreSQL 풀 크기(1–20, 기본 3).
- `PUBLIC_BASE_URL`: QR 승인 링크의 웹사이트 기준 URL. 프로덕션은 HTTPS를 사용합니다.
- `DEVELOPMENT_HTTP=1`: localhost 개발에서만 HTTP 예외를 허용합니다.
- `CORS_ORIGINS`: 쉼표로 나눈 정확한 브라우저 origin 목록. 와일드카드는 거부됩니다.
- `WEB_DIST`: `/auth/device`에서 제공할 웹 클라이언트 빌드 디렉터리.
- `MEDIA_DIR`: 정적 테스트 미디어 디렉터리(기본 `backend/media`).

비밀번호는 사용자별 무작위 salt와 Python `scrypt`로 저장합니다. DB에는 세션 및 QR 토큰의 해시만 저장합니다. 인증은 Bearer 헤더만 사용하고 쿠키는 사용하지 않습니다. 분당 요청 제한은 인스턴스 메모리 기반이라 여러 서버리스 인스턴스에 걸쳐 공유되지 않습니다. 이메일 검증·비밀번호 재설정·분산 rate-limit은 구현 범위에 포함되지 않았습니다.

QR 승인은 웹 로그인과 6자리 확인 코드가 모두 필요합니다. PSP 세션은 승인된 폴링 1회에만 반환되며 웹 계정 관리 권한을 갖지 않습니다. QR은 150초 후 만료됩니다. 앱/미디어 처리 범위는 테스트용 AMV이며 MP4/H.264 스트리밍은 구현되지 않았습니다.
