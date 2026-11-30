#!/bin/bash
# 회원가입 화면/플로우 확인
set -e
cd "$(dirname "$0")/.."
export GDK_BACKEND=x11
export GSK_RENDERER=cairo
pkill -x retrotalk-client 2>/dev/null || true
pkill -x retrotalk-serve 2>/dev/null || true
pkill -x Xvfb 2>/dev/null || true
rm -rf data/reg
rm -f "$HOME/.config/retrotalk/client.ini"
mkdir -p data/reg

./build/retrotalk-server --port 9090 --db data/reg/reg.db \
  --files data/reg/files --log data/reg/server.log --motd assets/motd.txt \
  > data/reg/server.out 2>&1 &
SPID=$!
trap 'kill $CPID $SPID $XPID 2>/dev/null || true' EXIT
sleep 1
Xvfb :99 -screen 0 1200x800x24 >/tmp/retrotalk-xvfb.log 2>&1 &
XPID=$!
sleep 1
DISPLAY=:99 ./build/retrotalk-client >/tmp/retrotalk-reg-ui.log 2>&1 &
CPID=$!
sleep 3

# 로그인 화면의 [회원가입]
DISPLAY=:99 xdotool mousemove 616 451 click 1
sleep 1
DISPLAY=:99 import -window root docs/screenshots/register.png

# carol 계정으로 가입
DISPLAY=:99 xdotool mousemove 585 310 click 1
DISPLAY=:99 xdotool type --delay 25 "carol"
DISPLAY=:99 xdotool key Tab
DISPLAY=:99 xdotool type --delay 25 "password123"
DISPLAY=:99 xdotool key Tab
DISPLAY=:99 xdotool type --delay 25 "password123"
DISPLAY=:99 xdotool key Tab
DISPLAY=:99 xdotool type --delay 25 "Carol"
DISPLAY=:99 xdotool mousemove 735 501 click 1
sleep 4
DISPLAY=:99 import -window root docs/screenshots/register-success.png
ls -l data/reg/reg.db

