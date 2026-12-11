#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
if [[ -f .env ]]; then set -a; source .env; set +a; fi
: "${PUBLIC_BASE_URL:?Set PUBLIC_BASE_URL to your HTTPS domain in backend/.env}"
export PUBLIC_BASE_URL
export WEB_DIST="${WEB_DIST:-$(pwd)/../web-client/dist}"
export MEDIA_DIR="${MEDIA_DIR:-$(pwd)/../media}"
export DATABASE_PATH="${DATABASE_PATH:-$(pwd)/data/animori.sqlite3}"
exec python3 -m uvicorn app:app --host 127.0.0.1 --port "${PORT:-8000}" --proxy-headers --forwarded-allow-ips=127.0.0.1 --no-access-log
