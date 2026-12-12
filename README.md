# Animori Browser

애니메이션 스트리밍 서비스를 위한 HTTPS 전용 브라우저 셸입니다. 서비스 도메인 허용 목록, 주소 라우팅 코어, 기기 로컬 방문 기록·북마크, 사용자 테마를 제공합니다.

## 기능

- Laftel, Crunchyroll, Netflix, Disney+, Prime Video의 공식 도메인으로만 라우팅
- HTTPS만 허용하고 임의 도메인, 평문 HTTP, 주소 내 계정 정보를 거부
- 선택한 서비스로 애니메이션 검색어 전달
- 다크·라이트 모드 및 미드나잇·페이퍼·플럼·오션 테마
- 방문 기록, 북마크, 테마를 현재 브라우저의 로컬 저장소에 보관
- 외부 서비스의 로그인·재생·계정 데이터는 Animori에서 수집하지 않음

## 실행

```sh
cd web-client
pnpm install --frozen-lockfile
pnpm test
pnpm build
pnpm dev
```

## Vercel 배포

Vercel에서 이 GitHub 저장소를 프로젝트로 연결하고 프로젝트 설정의 **Root Directory**를 `web-client`로 지정하세요. 프레임워크는 Vite, install command는 `pnpm install --frozen-lockfile`, build command는 `pnpm build`, output directory는 `dist`로 설정합니다. 프로젝트가 연결되면 Vercel이 설정에 따라 `main` push를 배포합니다. 이 저장소는 루트 URL(`/`) 기준으로 자산을 빌드합니다.

GitHub Actions는 `main` 및 `animori/browser-core` push에서 의존성을 고정 설치하고 테스트·프로덕션 빌드를 실행합니다. 빌드가 통과하면 각 커밋의 정적 사이트 ZIP을 고유한 `browser-<commit SHA>` 태그의 GitHub Release에 업로드합니다. Actions 워크플로는 Vercel 프로젝트 설정이나 배포를 변경하지 않습니다.

## 브라우저 코어와 한계

`src/browserCore.ts`는 도메인 허용 목록과 HTTPS 검증을 담당하는 Animori의 자체 라우팅 코어입니다. 이 프로젝트는 웹앱이므로 독립적인 Chromium/WebKit 렌더링 엔진을 포함하지 않습니다. 일부 스트리밍 사이트는 브라우저 내 iframe 표시를 차단하므로, 그런 경우 화면의 **공식 서비스 열기**를 사용해 해당 서비스의 공식 사이트에서 로그인·재생하세요. DRM 우회, 보호 영상 추출, 프록시 재생, 비공식 카탈로그/API 접근은 하지 않습니다.

이 코드는 PSP 앱이 아닙니다. PSP 하드웨어·펌웨어는 현대 스트리밍 서비스의 웹 런타임, 코덱 및 DRM을 지원하지 않으므로 브라우저로 대체할 수 없습니다.
