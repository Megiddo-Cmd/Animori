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

## 브라우저 코어와 한계

`src/browserCore.ts`는 도메인 허용 목록과 HTTPS 검증을 담당하는 Animori의 자체 라우팅 코어입니다. 이 프로젝트는 웹앱이므로 독립적인 Chromium/WebKit 렌더링 엔진을 포함하지 않습니다. 일부 스트리밍 사이트는 브라우저 내 iframe 표시를 차단하므로, 그런 경우 화면의 **공식 서비스 열기**를 사용해 해당 서비스의 공식 사이트에서 로그인·재생하세요. DRM 우회, 보호 영상 추출, 프록시 재생, 비공식 카탈로그/API 접근은 하지 않습니다.

이 코드는 PSP 앱이 아닙니다. PSP 하드웨어·펌웨어는 현대 스트리밍 서비스의 웹 런타임, 코덱 및 DRM을 지원하지 않으므로 브라우저로 대체할 수 없습니다.

## 공개 사이트 및 자동 배포

GitHub Pages 사이트: <https://megiddo-cmd.github.io/Animori/>. `main` 또는 `animori/browser-core`에 커밋을 push하면 GitHub Actions가 의존성을 고정 설치하고 테스트 및 프로덕션 빌드를 실행합니다. 통과하면 `main` 빌드는 GitHub Pages에 게시되며, 두 브랜치 모두 각 커밋별 정적 사이트 ZIP을 고유한 `browser-<commit SHA>` 태그의 GitHub Release에 업로드합니다. 워크플로는 GitHub Actions의 **Settings → Pages → Build and deployment → Source: GitHub Actions** 설정을 사용합니다.
