#!/bin/bash
# 서버 + 시드 데이터 + GTK 클라이언트를 띄우고 로그인/채팅 화면을 캡처한다.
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
DISPLAY=:99 ./build/retrotalk-client >/tmp/retrotalk-demo-ui.log 2>&1 &
CPID=$!
sleep 3

# 로그인 (아이디/비밀번호 입력 후 Enter)
DISPLAY=:99 xdotool mousemove 585 360 click 1
DISPLAY=:99 xdotool key ctrl+a
DISPLAY=:99 xdotool type --delay 25 "alice"
DISPLAY=:99 xdotool key Tab
DISPLAY=:99 xdotool key ctrl+a
DISPLAY=:99 xdotool type --delay 25 "password123"
DISPLAY=:99 xdotool key Return
sleep 4

# 로그인 직후 뜨는 MOTD 대화상자의 [접속] 버튼을 닫는다.
if DISPLAY=:99 xdotool search --name "MOTD" >/dev/null 2>&1; then
    DISPLAY=:99 xdotool mousemove 472 290 click 1
    sleep 1
fi

mkdir -p docs/screenshots
DISPLAY=:99 import -window root docs/screenshots/chat.png

# 채팅 입력 (로그인 직후 입력창에 포커스가 있다)
DISPLAY=:99 xdotool type --delay 25 "Hello from 1995!"
DISPLAY=:99 xdotool key Return
sleep 2
DISPLAY=:99 import -window root docs/screenshots/chat-message.png

# 테마 전환: Win95 -> CRT -> Amber (Ctrl+T)
DISPLAY=:99 xdotool key ctrl+t
sleep 1
DISPLAY=:99 import -window root docs/screenshots/chat-crt.png
DISPLAY=:99 xdotool key ctrl+t
sleep 1
DISPLAY=:99 import -window root docs/screenshots/chat-amber.png

echo "screenshots: docs/screenshots/chat.png, chat-message.png"
