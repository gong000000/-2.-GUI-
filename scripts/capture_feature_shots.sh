#!/bin/bash
# 5.1 구현 내용에 넣을 기능별 실행 화면 캡처
set -e
cd "$(dirname "$0")/.."
export GDK_BACKEND=x11
export GSK_RENDERER=cairo

pkill -x retrotalk-client 2>/dev/null || true
pkill -x retrotalk-serve 2>/dev/null || true
pkill -x Xvfb 2>/dev/null || true
rm -rf data/report-features
rm -f "$HOME/.config/retrotalk/client.ini"
mkdir -p data/report-features docs/screenshots

./build/retrotalk-server --port 9090 --db data/report-features/demo.db \
  --files data/report-features/files --log data/report-features/server.log --motd assets/motd.txt \
  > data/report-features/server.out 2>&1 &
SPID=$!
Xvfb :99 -screen 0 1200x800x24 >/tmp/retrotalk-xvfb.log 2>&1 &
XPID=$!
trap 'kill $CPID $SPID $XPID 2>/dev/null || true' EXIT
sleep 1
python3 scripts/seed_demo.py
python3 scripts/seed_file.py

start_client() {
    DISPLAY=:99 ./build/retrotalk-client >/tmp/retrotalk-feature.log 2>&1 &
    CPID=$!
    sleep 3
}
stop_client() {
    kill $CPID 2>/dev/null || true
    wait $CPID 2>/dev/null || true
    sleep 1
}
login() {
    local user="$1" pass="$2"
    DISPLAY=:99 xdotool mousemove 585 360 click 1
    DISPLAY=:99 xdotool key ctrl+a
    DISPLAY=:99 xdotool type --delay 20 "$user"
    DISPLAY=:99 xdotool key Tab
    DISPLAY=:99 xdotool key ctrl+a
    DISPLAY=:99 xdotool type --delay 20 "$pass"
    DISPLAY=:99 xdotool key Return
    sleep 4
}
close_motd() {
    DISPLAY=:99 xdotool mousemove 472 290 click 1
    sleep 1
}

# 1) 중복 ID 회원가입 에러
start_client
DISPLAY=:99 xdotool mousemove 616 451 click 1
sleep 1
DISPLAY=:99 xdotool mousemove 585 310 click 1
DISPLAY=:99 xdotool type --delay 20 "alice"
DISPLAY=:99 xdotool key Tab
DISPLAY=:99 xdotool type --delay 20 "password123"
DISPLAY=:99 xdotool key Tab
DISPLAY=:99 xdotool type --delay 20 "password123"
DISPLAY=:99 xdotool key Tab
DISPLAY=:99 xdotool type --delay 20 "Alice2"
DISPLAY=:99 xdotool mousemove 735 501 click 1
sleep 3
DISPLAY=:99 import -window root docs/screenshots/register-error.png
stop_client

# 2) 잘못된 비밀번호 로그인 에러
start_client
login "alice" "wrongpass"
DISPLAY=:99 import -window root docs/screenshots/login-error.png
stop_client

# 3) 정상 로그인 후 기능 화면
start_client
login "alice" "password123"
close_motd

# 3-1) #retro 방 입장/채팅
DISPLAY=:99 xdotool mousemove 60 196 click 1
sleep 2
DISPLAY=:99 xdotool mousemove 500 654 click 1
DISPLAY=:99 xdotool type --delay 20 "Welcome to the retro room!"
DISPLAY=:99 xdotool key Return
sleep 2
DISPLAY=:99 import -window root docs/screenshots/retro-room.png

# 3-2) RetroBot /help
DISPLAY=:99 xdotool mousemove 60 166 click 1
sleep 2
DISPLAY=:99 xdotool mousemove 500 654 click 1
DISPLAY=:99 xdotool type --delay 20 "/help"
DISPLAY=:99 xdotool key Return
sleep 2
DISPLAY=:99 import -window root docs/screenshots/retrobot.png

# 3-3) 타이핑 표시 (bob이 TYPING 전송)
DISPLAY=:99 python3 scripts/send_typing.py >/tmp/retrotalk-typing.log 2>&1 &
TPID=$!
sleep 1
DISPLAY=:99 import -window root docs/screenshots/typing.png
wait $TPID 2>/dev/null || true

# 3-4) 넛지
DISPLAY=:99 xdotool mousemove 984 654 click 1
sleep 0.2
DISPLAY=:99 import -window root docs/screenshots/nudge.png
sleep 1

# 3-5) 파일함 + 다운로드 저장 대화상자
DISPLAY=:99 xdotool mousemove 1070 61 click 1
sleep 2
DISPLAY=:99 xdotool mousemove 595 81 click 1
sleep 2
DISPLAY=:99 import -window root docs/screenshots/file-save.png
stop_client

echo "feature screenshots saved"
