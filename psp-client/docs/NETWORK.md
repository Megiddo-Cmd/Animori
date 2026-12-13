# PSP 브라우저 네트워크

## 구조

EBOOT는 PSP의 기존 XMB Wi-Fi 프로필을 사용해 사용자 지정 외부 HTTP forward proxy에 연결합니다. 사용자가 입력하는 주소는 `http://호스트:포트`이며 기본 bridge는 port `8888`입니다. C/libcurl 요청은 대상 사이트 URL을 absolute URI로 프록시에 전송합니다. PSP에서 대상 사이트로 직접 HTTPS 연결하거나 HTTPS `CONNECT`를 수행하지 않습니다. 제공된 Python bridge가 HTTP 요청을 받아 upstream HTTPS 요청을 처리하고 HTML을 레거시 형태로 변환합니다.

`net_browser_request()`는 HTTP GET/POST만 허용하고 8 KiB까지의 form body와 caller buffer 크기까지의 응답을 처리합니다. 네트워크 호출은 별도 PSP worker에서 실행되며, Wi-Fi 프로필 연결·요청·종료는 해당 worker가 소유합니다. URL 입력과 HTML 링크는 `http://` 또는 `https://`에서 시작할 수 있지만 HTML parser는 HTTPS를 HTTP로 바꿉니다. 제공된 브릿지는 plain HTTP proxy로만 동작하며 TLS `CONNECT`를 구현하지 않습니다.

## 보안과 사이트 호환성

PSP→bridge 구간은 평문 HTTP이고 bridge는 인증되지 않습니다. 사용자가 제공한 `proxy.py`는 POST body 전체를 stdout에 기록합니다. 따라서 비밀번호 및 기타 폼 입력이 네트워크와 브릿지 로그에 노출될 수 있습니다. 화면은 비밀번호 입력을 기본 마스킹하고 선택 입력에 □ 표시 토글을 제공하며, 비밀번호가 포함된 폼 제출에는 매번 ○ 확인을 요구합니다. 이 동작은 노출 위험을 제거하지 않으므로 공개 네트워크 및 실제 계정 사용을 피해야 합니다.

브릿지 구현은 개별 requests 호출을 사용하고 쿠키 jar를 보관하지 않습니다. 응답의 `Set-Cookie` 및 기타 상태 헤더를 PSP에 전달하지도 않습니다. 그러므로 지속적인 로그인 세션, CSRF가 세션 쿠키에 의존하는 폼, 복잡한 리다이렉트 흐름은 기대하지 말아야 합니다. 이 프로젝트는 계정 인증이나 DRM/접근제어 우회를 제공하지 않습니다.

Parser는 HTML DOM/CSS/JavaScript 엔진이 아닙니다. 제목, 본문 텍스트, 일부 블록 구분, 링크, 간단한 form/input/checkbox를 추출합니다. script/style/iframe/video/audio/canvas/SVG는 렌더링하지 않으며, JavaScript와 modern SPA는 동작하지 않습니다. 이미지 렌더링과 미디어 재생도 구현하지 않았습니다.

## Wi-Fi 설정

PSP의 WLAN 스위치를 켜고 XMB에서 연결 가능한 Infrastructure 프로필을 먼저 만듭니다. EBOOT `SELECT → 설정`에서 profile `1..10`을 선택합니다. 같은 사설 LAN에서 실행 중인 브릿지의 IP와 포트로 `http://<LAN-IP>:8888`을 지정해야 합니다. `127.0.0.1`은 PSP 자체를 가리키므로 PC에서 실행하는 브릿지 주소로 쓰지 마세요. 이 샌드박스에서는 외부 브릿지 서버를 배포하지 않았습니다.

## 오류 및 미검증 사항

- `net_browser_request()`의 음수 값은 인자·초기화·연결·전송·크기 제한 등 네트워크 계층 오류이며 `net_error()`는 제한된 설명 문자열을 반환합니다.
- HTTP 상태 `200..599`는 양수로 반환됩니다. 비정상 HTTP body는 화면에 간단히 파싱할 수 있습니다.
- 제공된 bridge와의 실제 PSP/에뮬레이터 연동, PSP 기기 성능·화면 배치·키 입력·Wi-Fi 호환은 아직 검증되지 않았습니다.
- GitHub Actions PSPDEV 컨테이너 빌드 성공은 EBOOT 컴파일 성공일 뿐, PSP 하드웨어 동작을 증명하지 않습니다.
