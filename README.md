# Animori Web

Animori의 React 웹 클라이언트와 PSP NetFront용 경량 웹 화면입니다. 기존 계정·QR 기기 승인 UI를 보존하고, 별도 `/psp/` 경로에 480×272 화면을 추가합니다. 이 저장소에는 웹 프런트엔드만 포함되며 API 서버는 별도로 운영됩니다.

## 웹 클라이언트 빌드 및 테스트

```sh
cd web-client
pnpm install --frozen-lockfile
pnpm test
pnpm build
```

Vercel에서는 `web-client/`를 프로젝트 루트로 설정하고 빌드 명령 `pnpm build`를 사용합니다. API origin이 기본값과 다르면 `VITE_API_BASE_URL`을 설정합니다. 현재 예시값은 `https://animori-api.vercel.app`입니다. API 서버는 웹 origin을 정확히 `CORS_ORIGINS`에 허용해야 합니다.

## PSP 화면

배포 후 `/psp/`에서 접근합니다. 정적 HTML/CSS와 ES5 스타일 JavaScript를 사용하며, 공개 테스트 카탈로그·검색·작품 정보·기존 API의 QR 연결 및 계정별 데이터 기능을 제공합니다. QR 연결은 기존 일회용·150초 승인 흐름을 사용하고, 세션 토큰은 페이지 메모리에서만 유지합니다. 공개 카탈로그와 사용자 버튼 설정만 브라우저 저장소에 둘 수 있으며 인증 토큰과 보호 영상은 캐시하지 않습니다.

십자키 이벤트와 화면 내 조작 버튼 및 키 매핑 설정을 제공하지만 PSP-3000 NetFront 실기기에서 입력 이벤트나 TLS 연결을 검증하지 않았습니다. 영상 재생은 공식 허용 경로 및 브라우저 호환성이 확인되지 않아 미지원입니다. 라프텔 인증·DRM·접근 제어 우회는 구현하지 않습니다.
