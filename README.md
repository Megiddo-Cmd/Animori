# Animori PSP Browser

Animori는 Sony PSP용 네이티브 홈브루 브라우저 프로젝트입니다. 웹사이트나 Tilefinch 기반 앱이 아니라 PSPSDK로 빌드하는 EBOOT입니다. PSP의 HTTP 클라이언트가 외부 Python 브릿지를 통해 페이지를 요청하고, EBOOT 자체의 간단한 렌더러가 텍스트·링크·일부 폼을 표시합니다.

## 지원 범위

브라우저는 일반 HTML 텍스트, 제목, 기본 문단, 링크, 텍스트·비밀번호 입력, 체크박스와 간단한 GET/POST 폼을 처리하도록 설계되었습니다. 링크와 폼 URL은 bridge의 HTTP forward-proxy 방식에 맞춰 HTTP로 정규화됩니다. JavaScript 실행, 현대적인 SPA, 복잡한 레이아웃/CSS, 미디어 재생, 쿠키 기반 로그인 세션 유지, 다운로드 브라우저 기능은 지원하지 않습니다. bridge 저장소도 로그인된 세션에 사용하지 말 것을 명시하고 있습니다.

비밀번호 입력은 기본적으로 마스킹하고, PSP 화면에서 선택한 비밀번호 입력값은 □ 키로 표시/숨김 전환할 수 있습니다. 비밀번호 값이 포함된 폼을 보낼 때마다 경고 화면이 나타나며 ○를 눌러야 전송됩니다. 이 경고는 위험을 제거하지 않습니다.

이 프로젝트는 Animori API, Laftel 계정, DRM, 구독 인증 또는 접근 제어와 통합되지 않습니다. 보호된 스트림을 우회하거나 추출하지 않습니다.

## 외부 Python 브릿지 준비

기본 외부 브릿지는 사용자가 제공한 [legacy-psp-browser-bridge](https://github.com/Maw1z/legacy-psp-browser-bridge)입니다. 해당 저장소를 사용자가 관리하는 컴퓨터나 신뢰하는 사설 LAN의 호스트에 직접 설치합니다.

```sh
git clone https://github.com/Maw1z/legacy-psp-browser-bridge.git
cd legacy-psp-browser-bridge
pip install -r requirements.txt
python3 proxy.py
```

브릿지는 `0.0.0.0:8888`에서 HTTP 프록시로 동작합니다. PSP의 XMB에서 사용 가능한 Wi-Fi 프로필을 구성한 뒤, EBOOT의 `SELECT → 설정`에서 브릿지 주소를 `http://<같은 LAN의 호스트 IP>:8888` 형태로 입력하고 기존 PSP Wi-Fi 프로필 번호를 고릅니다. 이어서 △ 키로 URL을 입력합니다. 예시 설정 파일은 `psp-client/server.txt.example`을 참고하세요. 실제 LAN 주소가 공개될 수 있어 `server.txt`는 Git에 포함하지 않습니다.

### 중요 보안 경고

브릿지의 PSP→프록시 연결은 HTTP 평문이고 인증이 없습니다. 확인한 `proxy.py`는 POST 본문 전체를 로그로 출력하기 때문에 비밀번호나 다른 입력값이 브릿지 호스트의 로그에 남을 수 있습니다. 브릿지는 upstream HTTPS 인증서를 검증하지만, 이는 PSP→브릿지 구간을 보호하지 않습니다. 공개 네트워크나 제삼자가 관리하는 호스트에 연결하지 말고, 실제 계정·비밀번호 제출은 권장하지 않습니다. 테스트할 때도 민감하지 않은 임시 계정만 사용하세요. 브릿지가 쿠키를 요청 간에 유지하지 않으므로 로그인 상태가 필요한 사이트는 정상 동작하지 않을 수 있습니다.

브릿지 저장소는 이 저장소에 복제하거나 수정하지 않았습니다. 프로젝트는 브릿지가 반환하는 HTML을 자체적으로 제한된 형태로 해석합니다.

## GitHub Actions로 EBOOT 받기

`main`에 push하면 `Build Animori PSP EBOOT` workflow가 호스트 파서 테스트 후 PSPDEV 컨테이너에서 `psp-client/EBOOT.PBP`를 빌드하고 Actions run에 30일 보관 artifact로 올립니다. GitHub의 **Actions → Build Animori PSP EBOOT → 해당 실행 → Artifacts**에서 `Animori-EBOOT-PBP`를 다운로드할 수 있습니다. `workflow_dispatch`로 실행하거나, GitHub Release를 Published 상태로 만들면 해당 Release에도 `EBOOT.PBP`가 첨부됩니다.

## 로컬 검증 및 빌드

호스트에서 HTML 파서 테스트를 실행합니다.

```sh
cd psp-client
gcc -std=c99 -Wall -Wextra -Werror -I include \
  src/browser/browser.c tests/browser_test.c -o /tmp/animori-browser-test
/tmp/animori-browser-test
```

PSP EBOOT는 PSPDEV/PSPSDK가 설정된 환경에서 빌드합니다.

```sh
cd psp-client
export PSPDEV=/path/to/pspdev
export PATH="$PSPDEV/bin:$PATH"
command -v psp-config
make clean && make
```

생성 파일은 `psp-client/EBOOT.PBP`이며 저장소에 커밋하지 않습니다. PSP 실기기 네트워크, 입력, 표시 및 프록시 동작은 아직 이 변경에서 검증되지 않았습니다. 성공적인 CI 빌드는 실기기 검증을 의미하지 않습니다.
