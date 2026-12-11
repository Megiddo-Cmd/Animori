# Laftel-PSP 독립 애니메이션 탐색 백엔드

FastAPI와 SQLite를 사용하는 독립형 테스트 백엔드입니다. 공식 Laftel API를 호출하거나 제휴를 주장하지 않습니다. 9개의 가상 작품과 시즌·에피소드 데이터가 새 DB에 자동으로 입력됩니다. 앱은 데이터베이스 파일을 별도로 지정하지 않으면 `backend/laftel_psp.sqlite3`를 사용합니다.

## 실행

```bash
cd backend
python3 -m venv .venv
. .venv/bin/activate
pip install -r requirements.txt
uvicorn app:app --host 0.0.0.0 --port 8000 --no-access-log
```

`--no-access-log`는 QR 폴링 자격 증명이 URL 쿼리 문자열에 나타날 수 있으므로 기본으로 권장합니다. TLS는 HTTPS 리버스 프록시에서 종료하세요. 이 서버가 제공하는 HTTPS URL은 실제 TLS를 구성하지 않으며, PSP 기본 통신이 TLS를 지원한다고 보장하지 않습니다. 실제 기기 통합 여부는 검증하지 않았습니다.

테스트는 각 테스트별 임시 SQLite 데이터베이스를 사용합니다.

```bash
cd backend
pytest -q
```

## 설정

환경 변수를 설정하려면 `.env.example`을 참고하여 프로세스 환경에 직접 값을 설정하세요(자동 dotenv 로딩은 포함하지 않음).

- `DATABASE_PATH`: SQLite 파일 경로
- `PUBLIC_BASE_URL`: 승인 웹 페이지에 표시할 공개 기준 URL. 기본값은 `https://localhost:8443`; QR 발급 시 HTTPS가 필수입니다.
- `DEVELOPMENT_HTTP=1`: `PUBLIC_BASE_URL`이 localhost/127.0.0.1/::1일 때만 HTTP 예외 허용. 개발 전용입니다.
- `CORS_ORIGINS`: 쉼표로 나눈 정확한 웹 origin 목록. `*`와 credentials 허용은 거부됩니다.
- `WEB_DIST`: 웹 클라이언트 빌드 디렉터리(기본 `../web-client/dist`). 빌드가 있으면 `/auth/device`에서 `index.html`을 제공합니다.
- `MEDIA_DIR`: 미디어 정적 파일 디렉터리(기본 `../media`). 없으면 `/media/*`는 404입니다.

계정 비밀번호는 Python 표준 라이브러리 scrypt, 사용자별 무작위 salt로 저장합니다. 세션 및 QR 비밀값은 SHA-256 해시만 DB에 저장합니다. 사용자 인증은 Bearer 헤더 전용이며 쿠키를 사용하지 않습니다. 브라우저의 Bearer 토큰은 서버 측 세션 저장소가 아닌 앱 메모리에 보관해야 합니다. JSON 이외의 API POST 본문은 거부됩니다. 로그인/가입 요청은 IP 및 경로별 분당 8회, 나머지 API는 분당 90회로 제한됩니다(프로세스 메모리 기반).

웹 로그인 세션은 QR 기기 승인, 계정 조회 및 기기 관리에 사용됩니다. QR 승인에서 발급되는 PSP 세션은 애니메이션 탐색/즐겨찾기/시청 기록만 사용할 수 있고 웹 계정/기기 관리 권한은 없습니다. QR 승인 비밀값은 URL fragment에만 포함되며 폴링 비밀값과 별개입니다. 승인에는 웹 Bearer 로그인과 화면의 6자리 확인 코드가 필요합니다. PSP 세션 토큰은 승인 후 폴링 한 번에서만 반환되고, QR은 150초 후 만료됩니다.

응답은 직렬화된 JSON 기준 64 KiB를 넘으면 반환을 거부하고, 목록 응답은 기본 20개/최대 50개로 제한됩니다. 프로덕션에서는 HTTPS 프록시, 보안 로그 설정, 영속 디스크 권한과 백업을 별도로 구성하세요. 인증 rate-limit은 단일 프로세스 한정이며, 대규모/다중 인스턴스 배포를 위한 분산 제한이나 자동화된 이메일 검증/비밀번호 재설정은 구현하지 않았습니다.
