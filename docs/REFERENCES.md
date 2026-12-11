# 개발 참고 자료

PSP SDK 환경과 설치 방법: [PSPDEV Ubuntu 설치](https://pspdev.github.io/installation/ubuntu.html) 및 [PSPSDK 공식 저장소](https://github.com/pspdev/pspsdk). 본 빌드에서는 PSPDEV의 `v20261203` Ubuntu 24.04 ARM64 배포본을 사용했습니다.

QR 인코딩은 [Nayuki QR-Code-generator C 구현](https://github.com/nayuki/QR-Code-generator/tree/master/c)을 사용합니다. PSP 테스트와 화면 캡처에는 [PPSSPP 오픈소스 에뮬레이터](https://github.com/hrydgard/ppsspp)의 headless 빌드를 사용했습니다.

폰트 및 네이티브 의존성 라이선스와 버전 출처는 `licenses/` 및 설치된 PSPDEV 도구체인에 동봉된 고지 파일을 확인하세요. 프로젝트는 라프텔 비공식이며 Sony, PlayStation, Laftel의 보증·제휴를 뜻하지 않습니다.


## Vercel 운영 자료

Vercel은 [FastAPI Python Functions](https://vercel.com/docs/frameworks/backend/fastapi)를 지원하며, [스토리지 안내](https://vercel.com/docs/storage)에서 Neon 등 Marketplace 데이터베이스 연결을 안내합니다. 데이터베이스 자격 증명은 [프로젝트 환경 변수](https://vercel.com/docs/environment-variables)를 통해 배포 환경에 보관해야 하며 Git 저장소에 넣지 않습니다. Serverless 환경에서는 DB 공급자가 안내하는 connection-pooling URL을 사용하고 동시 연결 수를 제한하도록 설계합니다.

Neon의 [가격 안내](https://neon.tech/pricing)는 2026-12-08 기준 Free 요금제를 월 $0, 신용카드 없이 시작 가능하다고 명시합니다. 프로젝트별 월 100 CU-hours, 1 GB 데이터베이스 저장 공간, 5 GB 전송량 한도도 함께 안내합니다. 한도 초과 시 Free 프로젝트의 컴퓨트는 다음 결제 주기까지 정지됩니다. [연결 풀 안내](https://neon.tech/docs/connect/connection-pooling)는 서버리스에서 hostname에 `-pooler`가 포함된 pooled URL을 권장하고, PgBouncer transaction mode에서 세션 단위 설정을 피하도록 설명합니다.

Neon의 [Vercel 통합 선택 가이드](https://neon.tech/docs/guides/vercel-postgres-transition-guide)는 Vercel-Managed 통합의 청구가 Vercel을 통해 이뤄지고, Neon-Managed/수동 연결은 Neon이 직접 청구한다고 설명합니다. 새 DB를 만들기 전 무료 한도와 선택한 연결 경로의 실제 결제 계정을 확인합니다.
