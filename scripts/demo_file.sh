#!/bin/bash
# 파일 업로드 UI 데모/검증
set -e
cd "$(dirname "$0")/.."
export GDK_BACKEND=x11
export GSK_RENDERER=cairo

pkill -x retrotalk-client 2>/dev/null || true
pkill -x retrotalk-serve 2>/dev/null || true
pkill -x Xvfb 2>/dev/null || true
rm -rf data/demo
rm -f "$HOME/.config/retrotalk/client.ini"
mkdir -p data/demo
cp assets/motd.txt "$HOME/retrotalk-upload.txt"

./build/retrotalk-server --port 9090 --db data/demo/demo.db \
  --files data/demo/files --log data/demo/server.log --motd assets/motd.txt \
  > data/demo/server.out 2>&1 &
SPID=$!
trap 'kill $CPID $SPID $XPID 2>/dev/null || true' EXIT
sleep 1
python3 scripts/seed_demo.py
Xvfb :99 -screen 0 1200x800x24 >/tmp/retrotalk-xvfb.log 2>&1 &
XPID=$!
sleep 1
DISPLAY=:99 ./build/retrotalk-client >/tmp/retrotalk-file-ui.log 2>&1 &
CPID=$!
sleep 3
DISPLAY=:99 xdotool mousemove 585 360 click 1
DISPLAY=:99 xdotool key ctrl+a
DISPLAY=:99 xdotool type --delay 25 "alice"
DISPLAY=:99 xdotool key Tab
DISPLAY=:99 xdotool key ctrl+a
DISPLAY=:99 xdotool type --delay 25 "password123"
DISPLAY=:99 xdotool key Return
sleep 4
if DISPLAY=:99 xdotool search --name "MOTD" >/dev/null 2>&1; then
    DISPLAY=:99 xdotool mousemove 472 290 click 1
    sleep 1
fi

# [FILE] 버튼
DISPLAY=:99 xdotool mousemove 1017 654 click 1
sleep 2
DISPLAY=:99 import -window root docs/screenshots/file-dialog.png
DISPLAY=:99 xdotool search --name "보낼 파일 선택" getwindowname %@ 2>/dev/null || true
# 홈 폴더로 이동한 뒤 파일 이름을 type-ahead로 선택
DISPLAY=:99 xdotool mousemove 66 58 click 1
sleep 1
DISPLAY=:99 xdotool mousemove 400 160 click 1
DISPLAY=:99 xdotool type --delay 30 "retrotalk-upload.txt"
sleep 1
DISPLAY=:99 import -window root docs/screenshots/file-selected.png
# 검색 결과의 파일 행을 선택한 뒤 [열기]
DISPLAY=:99 xdotool mousemove 300 87 click 1
sleep 1
DISPLAY=:99 xdotool mousemove 785 302 click 1
sleep 3
DISPLAY=:99 import -window root docs/screenshots/file-upload.png

# 파일함 열기
DISPLAY=:99 xdotool mousemove 1070 61 click 1
sleep 2
DISPLAY=:99 import -window root docs/screenshots/file-box.png

echo "--- db files/messages ---"
python3 scripts/db_dump.py data/demo/demo.db | tail -12
echo "--- server files ---"
ls -l data/demo/files | tail -5
