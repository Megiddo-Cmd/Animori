# Animori Web

Animori 웹 클라이언트는 PSP NetFront 우선의 경량 포털입니다. React 기반 화면 대신 단순 HTML/CSS와 레거시 브라우저를 고려한 JavaScript를 사용하며, 루트(`/`)와 `/psp/`에서 같은 480×272 포털을 제공합니다. 기존 FastAPI API와 계정·QR 기기 승인 계약은 유지하고, 별도 API 서버를 사용합니다.

## 개발·검증

```sh
cd web-client
pnpm install --frozen-lockfile
pnpm test
pnpm build
pnpm dev
```

Vercel 프로젝트 루트는 `web-client/`, 빌드 명령은 `pnpm build`로 설정합니다. API는 기본적으로 `https://animori-api.vercel.app`을 사용합니다. 별도 API를 운영한다면 `web-client/public/psp/psp.js`의 API origin을 해당 HTTPS 주소로 변경하고, 백엔드 `CORS_ORIGINS`에는 웹 사이트의 정확한 origin을 등록해야 합니다.

## 화면 및 인증

- `web-client/index.html`과 `web-client/public/psp/`가 PSP 포털을 제공합니다.
- `/auth/device#<approval-token>` 경로는 이 정적 클라이언트의 별도 승인 화면으로 연결됩니다. Animori 계정 로그인/가입 후 요청 코드를 확인하고 명시적으로 승인하거나 거절합니다.
- PSP 연결 토큰은 메모리에서만 유지합니다. 공개 카탈로그와 조작 설정만 로컬 캐시에 둘 수 있습니다.
- PSP 실기기 NetFront 버튼 이벤트와 TLS 동작은 아직 검증되지 않았습니다. 영상 재생은 공식 허용 경로와 호환성이 확인되지 않아 미지원입니다.
- 라프텔 인증·DRM·접근 제어 우회 및 보호 스트림 추출은 구현하지 않습니다.
