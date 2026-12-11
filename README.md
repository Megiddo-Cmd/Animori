# Animori PSP

PSP-3000을 대상으로 만든 독립 애니메이션 탐색 홈브루 프로토타입입니다. PSP용 실제 `EBOOT.PBP`, FastAPI·SQLite REST 백엔드, QR 기기 승인용 React 웹 클라이언트, 합법적인 생성 테스트 영상과 재현 도구를 포함합니다. 라프텔의 비공식 프로젝트이며 공식 API나 계정에 접속하지 않습니다.

## 지금 받을 파일

- PSP 앱: [`psp-client/EBOOT.PBP`](psp-client/EBOOT.PBP)
- 메모리스틱 설치 안내: 아래 **PSP 설치**
- 서버 운영 안내: [`backend/README.md`](backend/README.md)
- QR·네트워크 설계: [`docs/NETWORK.md`](docs/NETWORK.md)
- 테스트 영상 형식과 변환: [`docs/VIDEO.md`](docs/VIDEO.md)
- 최종 검증 결과: [`docs/VALIDATION.md`](docs/VALIDATION.md)
- 라이선스 고지: [`licenses/`](licenses/)

## PSP 설치

PSPDEV가 설치된 환경에서 빌드하려면 다음 명령을 실행합니다.

```sh
cd psp-client
export PATH="$PSPDEV/bin:$PATH"
make clean
make
```

`EBOOT.PBP`와 `assets/` 디렉터리 전체를 메모리스틱의 `PSP/GAME/LAFTEL/`에 복사합니다. 메모리스틱에서 `/PSP/GAME/LAFTEL/EBOOT.PBP`와 `/PSP/GAME/LAFTEL/assets/`가 나란히 있어야 합니다. 기본 샘플 카탈로그와 포스터 및 자체 생성 테스트 영상은 `assets/`에 포함되어 있습니다.

XMB에서 Animori PSP를 시작합니다. 네트워크 연결을 시험하려면 PSP의 시스템 설정에서 호환 가능한 Wi-Fi 프로필을 먼저 구성해야 합니다. Wi-Fi·TLS 기능의 실기기 동작은 검증하지 않았습니다.

## 서버와 QR 웹 클라이언트

필요 패키지는 각 프로젝트별 파일에 고정되어 있습니다. 아래에서 웹 클라이언트의 빌드 결과를 먼저 만들면 백엔드가 `/auth/device` 페이지로 제공합니다.

```sh
cd web-client
pnpm install --frozen-lockfile
pnpm test
pnpm build

cd ../backend
python3 -m venv .venv
. .venv/bin/activate
pip install -r requirements.txt
uvicorn app:app --host 127.0.0.1 --port 8000 --no-access-log
```

실제 PSP 연결에는 공개 HTTPS 주소, 유효한 인증서와 서버의 실제 공개 주소 설정이 필요합니다. [`backend/.env.example`](backend/.env.example)와 [`backend/Caddyfile.example`](backend/Caddyfile.example)을 바탕으로 배포 환경을 따로 구성하세요. `DEVELOPMENT_HTTP=1` 예외는 루프백 개발용일 뿐이며, 실제 PSP QR 인증에는 HTTPS를 사용해야 합니다.

계정·보관함·시청 기록은 프로젝트 자체의 SQLite 서버에서만 처리합니다. QR 승인에는 웹 사용자의 로그인과 코드 확인을 요구합니다. 토큰과 세션 권한을 분리하고, 일회용 PSP 세션 토큰은 승인 후 한 차례 조회에서만 반환합니다. 테스트용 기본 데이터는 전부 가상 작품입니다.

## 테스트

- PSPDEV로 PSP 프로그램 및 `EBOOT.PBP` 빌드: `cd psp-client && make`
- PPSSPP에서 부팅, 상세, 검색, 보관함, 셀프 테스트, 영상 재생, 이어보기: `python3 tools/test_psp.py --emulator <PPSSPPHeadless 경로> --modes boot detail search library selftest player resume`
- REST 백엔드: `cd backend && python3 -m pytest -q`
- 영상 컨테이너·변환: `python3 tools/test_amv.py`
- 웹 인증: `cd web-client && pnpm test && pnpm build`

최종 실행 결과는 [`docs/VALIDATION.md`](docs/VALIDATION.md)를 참고하세요.

## 구현 범위와 제한

- UI, 검색과 PSP 가상 키보드, 상세 보기, 보관함, 시청 위치, QR 계정 연결과 기기 세션 관리가 포함됩니다.
- 플레이어가 읽는 AMV1은 이 프로젝트 전용의 간단한 컨테이너입니다. JPEG 프레임과 PCM 오디오 샘플을 사용합니다.
- 표준 MP4/H.264 디코딩, 적응형·실시간 네트워크 스트리밍, 보호 콘텐츠 획득, DRM 우회는 구현하지 않았습니다.
- PPSSPP 화면 캡처에서는 일부 한글 문자가 읽기 어렵게 출력되는 문제가 관찰되었습니다. PSP-3000 실기기, 실제 Wi-Fi·TLS 연결과 PSP 스피커 오디오 출력은 검증하지 않았습니다.
- `docs/`에 있는 스크린샷과 테스트 JSON은 에뮬레이터 테스트 자료입니다. 운영 서비스 또는 실기기 적합성의 증명은 아닙니다.

## 라이선스

앱 라이선스는 [`LICENSE`](LICENSE)에서 확인하세요. 포함된 도구체인·런타임·폰트·라이브러리의 제3자 고지는 [`licenses/`](licenses/)에 있습니다. 앱은 Sony, PlayStation 또는 Laftel의 보증·제휴를 받지 않았습니다.
