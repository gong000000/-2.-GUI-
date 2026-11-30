#!/bin/bash
# RetroTalk UI 스크린샷 (개발/문서용)
# 사용법: bash scripts/screenshot.sh [출력파일]
set -e
cd "$(dirname "$0")/.."
OUT="${1:-/tmp/retrotalk-login.png}"
export GDK_BACKEND=x11
export GSK_RENDERER=cairo

Xvfb :99 -screen 0 1200x800x24 >/tmp/retrotalk-xvfb.log 2>&1 &
XPID=$!
trap 'kill $XPID 2>/dev/null || true' EXIT
sleep 1

DISPLAY=:99 ./build/retrotalk-client >/tmp/retrotalk-ui.log 2>&1 &
CPID=$!
sleep 4

DISPLAY=:99 import -window root "$OUT" 2>/tmp/retrotalk-import.log || true
DISPLAY=:99 xwininfo -root -tree >/tmp/retrotalk-windows.txt 2>&1 || true
kill $CPID 2>/dev/null || true
sleep 1
echo "screenshot: $OUT"
