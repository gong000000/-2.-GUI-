#!/bin/bash
# 보고서용 다이얼로그를 중앙에 배치해 캡처한다.
set -e
cd "$(dirname "$0")/.."
export GDK_BACKEND=x11
export GSK_RENDERER=cairo

pkill -x retrotalk-client 2>/dev/null || true
pkill -x retrotalk-serve 2>/dev/null || true
pkill -x Xvfb 2>/dev/null || true
rm -rf data/report-dialogs2
rm -f "$HOME/.config/retrotalk/client.ini"
mkdir -p data/report-dialogs2 docs/screenshots

./build/retrotalk-server --port 9090 --db data/report-dialogs2/demo.db \
  --files data/report-dialogs2/files --log data/report-dialogs2/server.log --motd assets/motd.txt \
  > data/report-dialogs2/server.out 2>&1 &
SPID=$!
Xvfb :99 -screen 0 1200x800x24 >/tmp/retrotalk-xvfb.log 2>&1 &
XPID=$!
trap 'kill $CPID $SPID $XPID 2>/dev/null || true' EXIT
sleep 1
python3 scripts/seed_demo.py
python3 scripts/seed_file.py

login_and_prepare() {
    DISPLAY=:99 ./build/retrotalk-client >/tmp/retrotalk-dialog2.log 2>&1 &
    CPID=$!
    sleep 3
    DISPLAY=:99 xdotool mousemove 585 360 click 1
    DISPLAY=:99 xdotool key ctrl+a
    DISPLAY=:99 xdotool type --delay 20 "alice"
    DISPLAY=:99 xdotool key Tab
    DISPLAY=:99 xdotool key ctrl+a
    DISPLAY=:99 xdotool type --delay 20 "password123"
    DISPLAY=:99 xdotool key Return
    sleep 4
}

place_dialog() {
    local title="$1" x="$2" y="$3"
    local wid
    wid=$(DISPLAY=:99 xdotool search --name "$title" 2>/dev/null | head -1)
    if [ -n "$wid" ]; then
        DISPLAY=:99 xdotool windowmove "$wid" "$x" "$y" 2>/dev/null || true
        sleep 1
    fi
}

capture_dialog() {
    local out="$1" bx="$2" by="$3" title="$4" dx="$5" dy="$6" wait="$7"
    login_and_prepare
    if [ "$out" != "motd.png" ]; then
        DISPLAY=:99 xdotool mousemove 472 290 click 1
        sleep 1
    fi
    if [ -n "$bx" ]; then
        DISPLAY=:99 xdotool mousemove "$bx" "$by" click 1
    fi
    sleep "$wait"
    place_dialog "$title" "$dx" "$dy"
    DISPLAY=:99 import -window root "docs/screenshots/$out"
    kill $CPID 2>/dev/null || true
    wait $CPID 2>/dev/null || true
    sleep 1
}

capture_dialog "motd.png" "" "" "MOTD" 340 230 2
capture_dialog "profile.png" 238 89 "프로필 편집" 400 250 2
capture_dialog "create-room.png" 238 137 "새 채팅방" 380 235 2
capture_dialog "members.png" 1016 61 "채팅방 멤버" 420 180 3
capture_dialog "file-dialog.png" 1017 654 "보낼 파일 선택" 190 250 2
capture_dialog "file-box.png" 1070 61 "RetroTalk 파일함" 280 170 2
echo "centered dialog screenshots saved"
