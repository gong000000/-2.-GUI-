# -*- coding: utf-8 -*-
"""RetroTalk 95 결과보고서 HWP/PDF 생성기.

Windows + 한컴오피스 + pyhwpx 환경에서 실행한다.
    python docs/build_report_hwp.py

- 표/그림/캡션/코드블록을 포함한 결과보고서를 새 HWP로 생성한다.
- docs/screenshots, docs/diagrams 의 실제 실행 화면과 다이어그램을 삽입한다.
- 결과: docs/REPORT_RetroTalk.hwp, docs/REPORT_RetroTalk.pdf
"""
from __future__ import annotations

import shutil
import sys
import tempfile
from pathlib import Path

import pandas as pd
from PIL import Image, ImageOps
from pyhwpx import Hwp

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"
SHOTS = DOCS / "screenshots"
DIAGS = DOCS / "diagrams"
TMP = Path(tempfile.gettempdir()) / "retrotalk_report"
FIGS = TMP / "figs"
TMP.mkdir(parents=True, exist_ok=True)
FIGS.mkdir(parents=True, exist_ok=True)

HWP_PATH = TMP / "RetroTalk_Report.hwp"
PDF_PATH = TMP / "RetroTalk_Report.pdf"

# 새 문서를 강제로 생성한다. Hwp() 기본값은 실행 중인 한컴 문서에 붙기 때문에
# 이전 보고서가 열려 있으면 내용이 뒤에 덧붙는다.
hwp = Hwp(new=True)

NAVY = hwp.rgb_color(31, 78, 121)
DARK = hwp.rgb_color(51, 51, 51)
GRAY = hwp.rgb_color(102, 102, 102)
BODY = hwp.rgb_color(17, 17, 17)
CODE_BG = hwp.rgb_color(242, 242, 242)


# ---------------------------------------------------------------------------
# 이미지 준비
# ---------------------------------------------------------------------------
def prepare_shot(name: str, crop_app: bool = True) -> Path:
    im = Image.open(SHOTS / name).convert("RGB")
    if crop_app and im.width >= 1120 and im.height >= 740:
        im = im.crop((0, 0, 1120, 740))
    im = ImageOps.expand(im, border=2, fill=(31, 78, 121))
    out = FIGS / name
    im.save(out)
    return out


def prepare_plain(name: str) -> Path:
    im = Image.open(DIAGS / name).convert("RGB")
    out = FIGS / name
    im.save(out)
    return out


def prepare_terminal(name: str) -> Path:
    im = Image.open(SHOTS / name).convert("RGB")
    gray = im.convert("L")
    mask = gray.point(lambda p: 255 if p > 28 else 0)
    bbox = mask.getbbox()
    if bbox:
        left, top, right, bottom = bbox
        pad = 8
        im = im.crop((max(0, left - pad), max(0, top - pad),
                      min(im.width, right + pad), min(im.height, bottom + pad)))
    im = ImageOps.expand(im, border=2, fill=(31, 78, 121))
    out = FIGS / name
    im.save(out)
    return out


# ---------------------------------------------------------------------------
# HWP 조판 헬퍼
# ---------------------------------------------------------------------------
def font(size=9.5, bold=False, color=BODY, italic=False,
         face="맑은 고딕", shade=None):
    kwargs = dict(FaceName=face, Height=size, Bold=bold, Italic=italic,
                  TextColor=color)
    if shade is not None:
        kwargs["ShadeColor"] = shade
    hwp.set_font(**kwargs)


def para(align="Justify", line=165, before=0.0, after=1.8, keep=False):
    hwp.set_para(AlignType=align, LineSpacing=line,
                 PrevSpacing=before, NextSpacing=after,
                 KeepWithNext=1 if keep else 0)


def p(text, size=9.5, align="Justify", before=0.0, after=2.0):
    font(size)
    para(align, 165, before, after)
    hwp.insert_text(text)
    hwp.BreakPara()


def h1(text):
    font(15.5, True, NAVY)
    para("Left", 140, 10, 2, True)
    hwp.insert_text(text)
    hwp.BreakPara()


def h2(text):
    font(11.5, True, NAVY)
    para("Left", 145, 6, 1.5, True)
    hwp.insert_text(text)
    hwp.BreakPara()


def h3(text):
    font(10, True, DARK)
    para("Left", 150, 4, 1.0, True)
    hwp.insert_text(text)
    hwp.BreakPara()


def caption(text, center=True):
    font(8.5, False, GRAY)
    para("Center" if center else "Left", 120, 0, 3)
    hwp.insert_text(text)
    hwp.BreakPara()


def table(headers, rows, cap=None, size=8.5, align="Left"):
    if cap:
        font(8.5, True, DARK)
        para("Left", 130, 3, 1, True)
        hwp.insert_text(cap)
        hwp.BreakPara()
    font(size)
    para(align, 125, 1, 1)
    df = pd.DataFrame(rows, columns=headers)
    hwp.table_from_data(df, index=False, header=True, header_bold=True,
                        treat_as_char=True, cell_fill=(217, 226, 243))

    # 표 셀은 기본 문단 모양이 양쪽 정렬이라 짧은 영문 토큰이 줄마다 과도하게
    # 늘어난다. 셀을 하나씩 돌며 왼쪽 정렬로 바꿔 표를 촘촘하게 만든다.
    try:
        nr, nc = len(rows) + 1, len(headers)
        if hwp.get_into_nth_table(-1):
            for i in range(nr * nc):
                hwp.set_para(AlignType="Left", LineSpacing=118,
                             PrevSpacing=0, NextSpacing=0)
                if i < nr * nc - 1:
                    hwp.TableRightCell()
            hwp.HAction.Run("MoveDocEnd")
            hwp.Cancel()
    except Exception as e:
        print("table cell align skipped:", e)

    hwp.HAction.Run("MoveDocEnd")
    hwp.BreakPara()
    font(9.5)


def figure(path: Path, cap: str, max_w=150, max_h=105, center=True):
    im = Image.open(path)
    iw, ih = im.size
    scale = min(max_w / iw, max_h / ih)
    wm, hm = int(round(iw * scale)), int(round(ih * scale))
    font(9.5)
    para("Center" if center else "Left", 100, 2, 1)
    hwp.insert_picture(str(path), sizeoption=1, width=wm, height=hm)
    hwp.BreakPara()
    caption(cap)


def code_block(lines):
    font(8.3, face="Consolas", color=DARK, shade=CODE_BG)
    hwp.set_para(AlignType="Left", LineSpacing=130,
                 PrevSpacing=2, NextSpacing=1, KeepLinesTogether=1)
    for i, line in enumerate(lines):
        hwp.insert_text(line)
        if i < len(lines) - 1:
            hwp.BreakLine()
    hwp.BreakPara()
    font(9.5)


def bullets(items, size=9.5):
    font(size)
    for item in items:
        hwp.set_para(AlignType="Justify", LineSpacing=160,
                     LeftMargin=5, Indentation=-2,
                     PrevSpacing=0, NextSpacing=1.2)
        hwp.insert_text("• " + item)
        hwp.BreakPara()


def pagebreak():
    hwp.BreakPage()
    font(9.5)


def spacer(n=1):
    font(9.5)
    for _ in range(n):
        hwp.BreakPara()


# ---------------------------------------------------------------------------
# 표지
# ---------------------------------------------------------------------------
try:
    hwp.set_pagedef({"PaperWidth": 210, "PaperHeight": 297,
                     "TopMargin": 20, "BottomMargin": 20,
                     "LeftMargin": 20, "RightMargin": 20}, "all")
    spacer(4)
    font(26, True, NAVY)
    para("Center", 130, 0, 4)
    hwp.insert_text("오픈소스 프로젝트 결과보고서")
    hwp.BreakPara()

    font(18, True, DARK)
    para("Center", 140, 2, 2)
    hwp.insert_text("RetroTalk 95")
    hwp.BreakPara()

    font(12, False, GRAY)
    para("Center", 140, 0, 12)
    hwp.insert_text("90년대 감성 GUI 메신저")
    hwp.BreakPara()

    table(["항목", "내용"], [
        ("교과목명", "오픈소스 프로젝트 (전공설계)"),
        ("담당교수", "김성우"),
        ("프로젝트 주제", "RetroTalk 95 — 90년대 감성 GUI 메신저"),
        ("팀 구성원", "류동엽 (20223154), 강동우 (20223080)"),
        ("개발 환경", "Linux/WSL2 Ubuntu, gcc, make, GTK4, SQLite3, OpenSSL, pthread"),
        ("프로젝트 주소", "https://github.com/gong000000/-2.-GUI-"),
        ("라이선스", "MIT License"),
    ], size=9)

    spacer(2)
    font(10.5, False, DARK)
    para("Center", 140, 0, 1)
    hwp.insert_text("2026. 11. 30.")
    hwp.BreakPara()
    font(10.5, True, NAVY)
    para("Center", 140, 0, 4)
    hwp.insert_text("류동엽 · 강동우")
    hwp.BreakPara()

    figure(prepare_shot("chat.png"), "RetroTalk 95 실행 화면",
           max_w=120, max_h=80)

    pagebreak()

    # -----------------------------------------------------------------------
    # 요약
    # -----------------------------------------------------------------------
    h1("요약")
    p("본 보고서는 C11, GTK4, POSIX TCP 소켓, pthread, SQLite3, OpenSSL을 이용하여 "
      "채팅과 파일 전송이 가능한 GUI 메신저 ‘RetroTalk 95’를 설계·구현한 결과를 "
      "기술한다. 본 프로젝트는 단순한 채팅 예제를 넘어, 자체 프레임 프로토콜, "
      "채팅방/회원 영속화, 파일 업로드·다운로드·이어받기·SHA-256 무결성 검증, "
      "서버 내장 봇, 관리자 콘솔, 3가지 레트로 테마를 포함한다.")
    p("서버는 클라이언트별 pthread와 poll 기반 accept 루프를 사용하고, SQLite3에 "
      "회원·방·메시지·파일 메타데이터를 저장한다. 비밀번호는 PBKDF2-HMAC-SHA256"
      "(120,000회, 16바이트 랜덤 솔트)으로 저장하며, 파일은 64KB 청크로 전송하고 "
      "다운로드 중단 시 .part 파일과 offset을 이용해 이어받는다. 전체 파일의 "
      "SHA-256을 비교하여 무결성을 검증한다.")
    p("GUI는 GTK4 Widgets로 구현했으며, Win95/CRT/Amber 테마, 넛지, 타이핑 표시, "
      "읽음 표시, 안 읽은 메시지 배지, 파일함, 프로필/멤버/MOTD 다이얼로그를 "
      "제공한다. 단위 테스트 3종과 실제 서버를 기동하는 통합 테스트가 모두 "
      "통과했으며, 300KB 파일을 100KB 지점에서 중단한 뒤 이어받아 전체 "
      "SHA-256이 일치함을 검증했다. 구현 소스는 include/와 src/를 합쳐 9,356줄이다.")
    p("키워드: 소켓 프로그래밍, GTK4, 메신저, 파일 전송, 이어받기, SHA-256, "
      "SQLite, PBKDF2, pthread", size=9, align="Left", before=3)

    pagebreak()

    # -----------------------------------------------------------------------
    # 1. 프로젝트 개요
    # -----------------------------------------------------------------------
    h1("1. 프로젝트 개요")

    h2("1.1 배경 및 동기")
    p("팀 프로젝트를 진행하면 채팅, 공지, 자료 공유가 카카오톡·메일·클라우드에 "
      "흩어지고, “그 파일 어디 있더라?”를 반복하게 된다. 채팅방에서 공유한 파일은 "
      "대화가 길어지면 묻히고, 누가 어떤 자료를 올렸는지 확인하기 어렵다. "
      "본 프로젝트는 이 문제를 팀 프로젝트에 특화된 LAN 메신저로 해결하는 것을 "
      "목표로 했다.")
    p("동시에 “메신저”라는 과제의 필수 요소(채팅방, 사용자 등록, GUI, 파일 전송)에 "
      "90년대 감성이라는 일관된 디자인 콘셉트를 입혔다. Win95풍의 회색 베벨, "
      "CRT 녹색 모니터, Amber 터미널 테마, ‘넛지’와 ‘56k 모뎀’ 같은 요소는 "
      "단순한 장식이 아니라, 딱딱한 시스템 프로그래밍 주제를 즐겁게 시연하기 위한 "
      "장치다.")

    h2("1.2 목표와 범위")
    bullets([
        "채팅방 구성과 사용자 등록 기능을 가진 TCP 소켓 서버 구현",
        "개인과제에서 익힌 소켓 채팅 구조(accept → client thread → recv/send)를 확장한 채팅 기능",
        "GTK4 Widgets 기반 GUI 클라이언트 구현 및 적용",
        "FTP의 STOR/RETR/REST 개념을 참고한 파일 업로드/다운로드/이어받기",
        "파일 SHA-256 무결성 검증, 자체 프레임 프로토콜, 봇/관리자/테마로 기술적 깊이와 창의성 확보",
    ])
    p("범위는 2인 팀이 약 5주(학사 일정 11~15주)에 완성할 수 있도록 필수, 시그니처, "
      "스트레치로 구분했다. 음성/영상 통화, E2E 암호화, 모바일 앱은 범위에서 "
      "제외하고 핵심 메신저 기능의 완성도에 집중했다.")

    h2("1.3 주요 결과")
    bullets([
        "필수 요구사항 4개(채팅방/회원 서버, 개인과제 확장, GTK GUI, 파일 전송)를 모두 구현",
        "파일 전송을 64KB 청크, offset 이어받기, SHA-256 체크섬으로 심화",
        "SQLite3 영속화, PBKDF2 비밀번호, 자체 8바이트 프레임 프로토콜, 클라이언트별 pthread",
        "RetroBot, 관리자 콘솔, 넛지/타이핑/읽음, Win95/CRT/Amber 테마",
        "단위 테스트 3종 + 실제 서버 통합 테스트 통과, 300KB 파일 이어받기 검증",
        "include/ + src/ 9,356줄, MIT License, GitHub 공개 저장소",
    ])

    h2("1.4 보고서 구성")
    p("2장은 설계 구성 요소, 3장은 설계 제한 요소, 4장은 요구사항 분석·아키텍처·"
      "프로토콜·DB·파일 전송·GUI·구현·코드 레벨 상세를 다룬다. 5장은 구현 결과와 "
      "테스트, 완성도, 일정, 역할, 위험 처리를 정리하고 6장에서 소감을 기술한다.")

    # -----------------------------------------------------------------------
    # 2. 설계 구성 요소
    # -----------------------------------------------------------------------
    h1("2. 설계 구성 요소")
    p("설계지침서의 구성 요소와 본 프로젝트의 연결은 다음과 같다. 특히 기존 "
      "라이브러리(GTK4, SQLite3, OpenSSL, pthread)와 개인과제의 소켓 채팅 구조를 "
      "재사용하여 새로운 응용 프로그램으로 발전시킨 점을 ‘합성’ 요소로 보았다.")

    table(["구성 요소", "RetroTalk 적용 (설계지침서 연결)"], [
        ("목표/기준 설정", "팀 프로젝트용 LAN 메신저로 범위를 고정하고, 3개 클라이언트·파일 이어받기·체크섬 일치를 측정 기준으로 설정"),
        ("합성", "GTK4, SQLite3, OpenSSL, POSIX pthread를 활용하고 개인과제 소켓 채팅 구조를 확장"),
        ("분석", "유스케이스, 프로토콜 명세, ERD, 스레드 모델, 파일 전송 시퀀스 작성"),
        ("제작", "서버/클라이언트/파일 전송/봇/관리자/테마 구현, Makefile 빌드"),
        ("시험", "단위 테스트, 실제 서버 통합 테스트, Xvfb GUI 시나리오, 300KB 파일 이어받기"),
        ("결과 도출", "기능 시연, 테스트 결과, 완성도/일정/역할/위험 평가"),
        ("기타", "MIT LICENSE, README, 프로토콜/아키텍처/계획/보고서 문서화"),
    ], cap="<표 1> 설계 구성 요소와 프로젝트의 연결")

    h2("2.1 개인과제 소켓 채팅의 확장")
    p("개인과제에서 구현한 소켓 채팅의 기본 뼈대는 socket() → bind() → listen() → "
      "accept() → client thread → recv()/send() → close()이다. RetroTalk는 이 "
      "뼈대를 유지하면서 다음 계층을 추가했다.")
    table(["개인과제 요소", "RetroTalk 확장"], [
        ("단일 클라이언트 recv/send", "클라이언트별 pthread, send_lock, 방 단위 브로드캐스트"),
        ("문자열 메시지", "8바이트 길이 프레임 + NUL 구분 UTF-8 필드 + 파일 청크"),
        ("메모리상의 사용자", "SQLite users 테이블 + PBKDF2 솔트 해시 + 역할/차단"),
        ("방 개념 없음", "rooms, room_members, 공개/비공개(비밀번호) 방"),
        ("파일 전송 없음", "업로드/다운로드/offset 이어받기/SHA-256/파일함"),
        ("콘솔 UI", "GTK4 GUI + 3개 테마 + 전송 패널 + 다이얼로그"),
    ], cap="<표 2> 개인과제 소켓 채팅 구조의 확장")

    h2("2.2 개발 환경")
    table(["항목", "내용"], [
        ("운영체제", "Linux / WSL2 Ubuntu 26.04"),
        ("컴파일러/빌드", "gcc 15, GNU Make, pkg-config"),
        ("GUI", "GTK4 4.22 (GtkFileDialog 사용, 4.10 이상 필요)"),
        ("네트워크", "POSIX TCP/IPv4, pthread"),
        ("데이터베이스", "SQLite3 3.46 (WAL, foreign key, prepared statement)"),
        ("암호", "OpenSSL 3.5 (PBKDF2-HMAC-SHA256, SHA-256)"),
    ], cap="<표 3> 개발 환경")

    # -----------------------------------------------------------------------
    # 3. 설계 제한 요소
    # -----------------------------------------------------------------------
    h1("3. 설계 제한 요소")
    p("설계 제한 요소를 경제성, 안정성/신뢰성, 생산성/내구성, 미학, 윤리성, "
      "산업표준으로 나누어 검토했다. 아래 표는 각 요소의 핵심 고려 사항과 대응을 "
      "요약한 것이고, 이어지는 절에서 상세히 설명한다.")
    table(["제한 요소", "고려 사항과 대응/결과"], [
        ("경제성", "2인·5주·1,000~10,000줄 → 9,356줄, 무료 오픈소스만 사용, Makefile 빌드"),
        ("안정성", "외부 환경 변화에도 동작 → 프레임/파일 상한, timeout, wake pipe, refcount, 예외 처리"),
        ("신뢰성", "메시지/파일 손실 방지 → SQLite WAL, 히스토리, SHA-256, .part 보존"),
        ("생산성", "모든 기능 동작/응용 가능 → 모듈 분리, 팀 프로젝트/LAN 커뮤니티 적용"),
        ("미학", "보기 좋고 사용하기 쉬워야 함 → 3개 테마, 태그 색상, 넛지/타이핑/읽음/파일 패널"),
        ("윤리성", "개인정보/보안 → PBKDF2, 상수 시간 비교, 파일명 sanitize, 넛지 쿨다운"),
        ("산업표준", "표준 기술 사용 → TCP/IP, UTF-8, SHA-256, PBKDF2, SQLite, POSIX, GTK4"),
    ], cap="<표 4> 설계 제한 요소 요약")

    h2("3.1 경제성")
    p("2인 팀이 한 학기에 구현 가능한 1,000~10,000줄 범위를 고려했다. 실제 구현은 "
      "include/와 src/를 합쳐 9,356줄이며, 외부 유료 API나 클라우드 서비스 없이 "
      "모든 기능이 로컬에서 동작한다. 기능을 많이 나열하기보다 ‘채팅 → 파일 → "
      "이어받기’의 핵심 흐름을 깊게 만드는 데 집중했다.")

    h2("3.2 안정성과 신뢰성")
    p("프레임 최대 1MiB, 파일 최대 100MiB, 필드 최대 2,048개, 청크 64KiB로 상한을 "
      "두어 비정상 입력이 메모리를 고갈시키지 않게 했다. 수신은 5초 타임아웃과 "
      "180초 idle 종료를 사용하고, 서버 종료 시 wake pipe로 poll()을 깨운다. "
      "클라이언트 수명은 refcount로 관리하여 브로드캐스트 중 해제되는 경쟁 상태를 "
      "방지했다. 메시지/파일은 SQLite WAL에 저장하고, 파일은 SHA-256으로 검증한다.")

    h2("3.3 생산성과 내구성")
    p("서버/클라이언트/공통 모듈을 분리하고 Makefile 하나로 빌드하도록 했다. "
      "프로토콜, DB, 암호, 파일 전송, GUI가 독립 모듈이므로 기능 추가와 테스트가 "
      "쉽다. 팀 프로젝트뿐 아니라 소규모 LAN 커뮤니티, 사내 자료 공유 등으로 "
      "응용할 수 있다.")

    h2("3.4 미학과 사용성")
    p("Win95/CRT/Amber 3개 테마를 CSS로 구현했고, 채팅 시간/닉네임/시스템/귓속말/"
      "파일/이모트를 색으로 구분했다. 넛지, 타이핑 표시, 읽음 표시, 안 읽은 배지, "
      "파일 전송 패널, MOTD/프로필/멤버 다이얼로그로 사용성을 보완했다.")

    h2("3.5 윤리성과 사회적 영향")
    p("비밀번호는 PBKDF2-HMAC-SHA256(120,000회, 16바이트 랜덤 솔트)으로 저장하고 "
      "평문을 저장하지 않는다. 로그인 비교는 CRYPTO_memcmp()로 상수 시간 비교를 "
      "한다. 파일명은 basename + 위험 문자 치환으로 path traversal을 막고, 넛지는 "
      "10초 쿨다운을 두어 반복 괴롭힘을 줄였다.")

    h2("3.6 산업표준")
    p("TCP/IP, UTF-8, SHA-256, PBKDF2, SQLite, POSIX pthread, GTK4를 사용했다. "
      "파일 전송은 FTP(RFC 959)의 STOR/RETR/REST 개념을 참고했고, 단일 연결 "
      "프레임 방식과의 trade-off를 4.5절에서 비교했다.")

    pagebreak()

    # -----------------------------------------------------------------------
    # 4. 설계 내용
    # -----------------------------------------------------------------------
    h1("4. 설계 내용")

    h2("4.1 요구사항 분석")
    p("기능 요구사항은 필수 4개 과제를 중심으로 12개 항목으로 정리했고, 각 항목의 "
      "구현 방법과 결과를 함께 기록했다. 비기능 요구사항은 동시 접속, 영속화, "
      "파일 크기/속도, 테스트 가능성으로 나누었다.")

    table(["ID / 요구사항", "구현 방법 및 결과"], [
        ("FR-01 회원가입/로그인/중복 ID", "users UNIQUE, PBKDF2, LOGIN/REGISTER 프레임 — 완료"),
        ("FR-02 채팅방 생성/입장/퇴장", "rooms, room_members, ROOM_CREATE/JOIN/LEAVE — 완료"),
        ("FR-03 1:N 채팅/히스토리", "messages, CHAT/HISTORY, SQLite 조회 — 완료"),
        ("FR-04 1:1 귓속말", "/w, DM 프레임(온라인 사용자) — 완료"),
        ("FR-05 사용자/방/멤버 목록", "USER_LIST, ROOM_LIST, ROOM_USERS — 완료"),
        ("FR-06 파일 업로드/다운로드", "FILE_UPLOAD_*, FILE_DOWNLOAD, 64KB CHUNK — 완료"),
        ("FR-07 이어받기/무결성", ".part + offset + SHA-256 — 완료"),
        ("FR-08 GTK4 GUI", "로그인/로비/채팅/파일함/프로필/멤버/MOTD — 완료"),
        ("FR-09 테마/넛지/타이핑/읽음", "CSS 테마, NUDGE, TYPING, READ_STATE — 완료"),
        ("FR-10 봇/관리자", "RetroBot 명령, 관리자 콘솔/명령 — 완료"),
        ("NFR-01 3개 클라이언트 동시 접속", "클라이언트별 pthread, send_lock — 검증"),
        ("NFR-02 서버 재시작 후 데이터 유지", "SQLite WAL, 파일 저장 — 검증"),
    ], cap="<표 5> 기능/비기능 요구사항")

    p("비기능 요구사항은 다음과 같다.")
    bullets([
        "3개 클라이언트가 동시에 접속해도 채팅/파일 전송이 동작할 것",
        "100MB 이하 파일, 64KB 청크, 진행률/속도/취소/이어받기",
        "서버 재시작 후에도 사용자/방/메시지/파일 메타데이터 유지",
        "make 한 번으로 서버/클라이언트 빌드, make test로 단위/통합 테스트",
        "실패한 다운로드는 .part를 남겨 offset부터 재개",
    ])

    pagebreak()
    h2("4.2 시스템 아키텍처")
    p("전체 구조는 GTK4 클라이언트, C 서버, SQLite3/파일 저장소의 3계층이다. "
      "클라이언트는 UI/접속/수신/업로드 스레드로, 서버는 accept 루프/세션 스레드/"
      "다운로드 스레드/봇/관리자 콘솔로 역할을 나눴다.")
    figure(prepare_plain("architecture.png"),
           "<그림 1> RetroTalk 전체 아키텍처", max_w=160, max_h=95)

    table(["모듈 (핵심 파일)", "역할"], [
        ("공통 (src/common/*)", "프레임/필드, SHA-256/PBKDF2, 유틸, 로그"),
        ("서버 코어 (server.c)", "accept, 세션 수명, 브로드캐스트"),
        ("세션 (session.c)", "회원/방/채팅/귓속말/넛지/읽음 디스패치"),
        ("DB (db.c)", "SQLite 스키마/CRUD/mutex"),
        ("파일 (files.c)", "업로드 상태, 다운로드 스레드, 이어받기, SHA-256"),
        ("봇/관리자 (bot.c, admin.c)", "RetroBot 명령, 콘솔/킥/공지"),
        ("GTK 클라이언트 (src/client/*)", "로그인/채팅/파일함/다이얼로그/테마"),
    ], cap="<표 6> 주요 모듈")

    h3("스레드 모델")
    bullets([
        "서버 메인: poll()로 listen socket과 종료 wake pipe를 감시",
        "클라이언트 세션: 1 client = 1 pthread, recv 5초 타임아웃, 180초 idle 종료",
        "다운로드: 요청별 detached thread, 64KB 청크, cancel 플래그",
        "클라이언트: GTK 메인 + 접속 + 수신 + 업로드, 위젯은 메인 스레드만 접근",
        "네트워크 이벤트는 g_idle_add()로 GTK 메인 스레드에 전달",
    ])

    pagebreak()
    h2("4.3 프로토콜 설계")
    p("RetroTalk는 TCP 위에 8바이트 길이 프레임을 사용한다. 제어 메시지는 NUL로 "
      "구분한 UTF-8 필드의 연속이고, 파일 청크만 바이너리 헤더를 사용한다. "
      "모든 숫자는 big-endian이며, 프레임 최대 1MiB, 파일 최대 100MiB, 청크 "
      "64KiB로 제한했다.")
    figure(prepare_plain("protocol.png"),
           "<그림 2> 제어 프레임과 파일 청크 프레임", max_w=135, max_h=105)

    table(["구분", "대표 타입과 역할"], [
        ("인증", "REGISTER, LOGIN, WELCOME, ERROR — 회원가입/로그인/세션 시작"),
        ("방", "ROOM_CREATE/JOIN/LEAVE, ROOM_LIST, ROOM_USERS — 방 생성/입장/목록/멤버"),
        ("채팅", "CHAT, HISTORY, TYPING, NUDGE, DM — 메시지/히스토리/상태/귓속말"),
        ("읽음", "READ, READ_STATE — 마지막 읽은 메시지, 안 읽은 수"),
        ("파일", "FILE_UPLOAD_*, FILE_DOWNLOAD, FILE_CHUNK, FILE_DONE — 업로드/다운로드/이어받기"),
        ("관리", "PROFILE, ADMIN, MOTD, KICKED, SERVER_SHUTDOWN — 프로필/관리자/공지/종료"),
    ], cap="<표 7> 프로토콜 메시지 분류")

    table(["코드", "의미"], [
        ("0", "OK"),
        ("1", "인증 실패"),
        ("2", "대상 없음"),
        ("3", "권한 없음"),
        ("4", "프로토콜 오류"),
        ("5", "파일 오류"),
        ("6", "속도 제한(넛지 쿨다운)"),
        ("7", "서버 오류"),
        ("8", "중복"),
        ("9", "차단된 계정"),
    ], cap="<표 8> 에러 코드")

    h3("설계 결정")
    bullets([
        "FTP처럼 제어/데이터 연결을 분리하지 않고 단일 TCP 연결에 프레임 타입을 두어 NAT/방화벽과 구현 복잡도를 줄였다.",
        "문자열 필드는 NUL 구분으로 단순화하고, 숫자는 10진 문자열로 보내 디버깅을 쉽게 했다.",
        "파일 청크는 [transfer_id][offset][data_len][data] 바이너리로 고정해 64KB 대용량 전송을 효율화했다.",
        "프레임/필드/파일 크기 상한과 5초 recv 타임아웃으로 비정상 입력을 방어했다.",
    ])

    h3("프레임 예시")
    code_block([
        "LOGIN       : type=0x02, fields=alice\\0password123\\0",
        "CHAT        : type=0x0A, fields=1\\0hello retro\\0",
        "FILE_CHUNK  : type=0x8F, tid=7, offset=65536, len=65536, data...",
        "READ_STATE  : type=0x8B, fields=1\\0Alice\\0last_read_id",
    ])
    p("위 예시처럼 제어 프레임은 NUL로 필드를 구분하고, 파일 청크만 별도의 "
      "바이너리 헤더를 사용한다. 프레임 길이는 헤더의 length 필드로 먼저 "
      "검증하므로 수신 측이 임의 크기의 payload를 할당하지 않는다.")

    h2("4.4 데이터베이스 설계")
    p("SQLite3에 users, rooms, room_members, messages, files 5개 테이블을 두었다. "
      "외래키로 참조 무결성을 유지하고, WAL, busy_timeout, prepared statement, "
      "mutex를 사용해 다중 스레드 환경에서 안전하게 접근한다. 안 읽은 메시지는 "
      "room_members.last_read_id보다 큰 messages.id의 개수로 계산하며, 방 목록 "
      "조회 시 서브쿼리로 unread를 함께 반환한다. 서버 재시작 후에도 last_read_id가 "
      "유지되어 읽음 상태가 보존된다.")
    figure(prepare_plain("erd.png"),
           "<그림 3> 데이터베이스 ERD", max_w=160, max_h=150)

    table(["테이블", "주요 컬럼과 설명"], [
        ("users", "id, username UNIQUE, password_hash, salt, nickname, role, banned — 회원/권한/차단"),
        ("rooms", "id, name UNIQUE, topic, owner_id, is_private, password_hash, is_system — 채팅방/비공개"),
        ("room_members", "room_id, user_id, joined_at, last_read_id — 방 멤버/읽음 위치"),
        ("messages", "id, room_id, sender_id, kind, content, file_id, created_at — 채팅/시스템/파일 메시지"),
        ("files", "id, room_id, uploader_id, name, size, sha256, stored_path — 파일 메타데이터"),
    ], cap="<표 9> 데이터베이스 스키마")

    h2("4.5 파일 전송 설계")
    p("파일 전송은 FTP의 STOR/RETR/REST 개념을 참고했다. 업로드는 클라이언트가 "
      "SHA-256을 먼저 계산해 BEGIN에 담고, 64KB 청크를 순서대로 보낸 뒤 END에서 "
      "서버가 전체 해시를 비교한다. 다운로드는 .part 파일의 현재 크기를 offset으로 "
      "보내 이어받고, DONE에서 전체 SHA-256을 비교한 뒤 최종 파일로 rename한다.")
    figure(prepare_plain("file-transfer.png"),
           "<그림 4> 파일 업로드와 다운로드/이어받기 흐름", max_w=145, max_h=195)

    h3("업로드 절차")
    bullets([
        "파일 선택 → SHA-256 계산 → FILE_UPLOAD_BEGIN(tid, room, name, size, sha)",
        "서버: data/files/<user>_<tid>_<name> 생성, SHA-256 컨텍스트 초기화",
        "FILE_UPLOAD_CHUNK × N (64KB, offset == received 검증)",
        "FILE_UPLOAD_END → 서버 SHA-256 비교 (불일치 시 파일 삭제 + ERROR)",
        "일치 시 files/messages 저장, CHAT(kind=FILE) + FILE_LIST 브로드캐스트",
    ])
    h3("다운로드/이어받기 절차")
    bullets([
        "저장 위치 선택, 기존 .part 크기를 offset으로 사용",
        "FILE_DOWNLOAD(tid, file_id, offset) → FILE_READY + CHUNK × N + DONE",
        "클라이언트: .part에 기록, 전체 SHA-256 비교, rename(.part, final)",
        "중단: FILE_CANCEL → .part 보존, 다시 요청 시 offset부터 재개",
    ])
    p("파일명은 basename + 위험 문자 치환으로 path traversal을 방지하고, 서버 "
      "저장 경로는 data/files/<user_id>_<transfer_id>_<sanitized_name>로 고정한다. "
      "파일 크기는 100MB로 제한하며, 청크는 최대 64KB이다.")

    table(["FTP", "RetroTalk"], [
        ("제어 연결 + 데이터 연결", "단일 TCP 연결 + 프레임 타입 (NAT/방화벽/구현 단순화)"),
        ("STOR", "FILE_UPLOAD_BEGIN + CHUNK + END (업로드)"),
        ("RETR", "FILE_DOWNLOAD + CHUNK (다운로드)"),
        ("REST offset", "FILE_DOWNLOAD의 offset (이어받기)"),
        ("TYPE I", "항상 바이너리"),
        ("무결성 검사 없음", "SHA-256 필수 (손상/변조 검출)"),
    ], cap="<표 10> FTP와 RetroTalk 파일 전송 비교")

    # -----------------------------------------------------------------------
    # 4.6 GUI
    # -----------------------------------------------------------------------
    h2("4.6 GUI 설계")
    p("GTK4 Widgets로 로그인, 로비, 채팅, 파일함, 프로필, 멤버, MOTD 화면을 "
      "구성했다. 모든 위젯은 GTK 메인 스레드에서만 접근하고, 네트워크 수신 "
      "스레드는 g_idle_add()로 이벤트를 전달한다. 아래 그림은 실제 실행 화면이다.")

    figure(prepare_shot("login.png"), "<그림 5> 로그인 화면 (Win95 테마)", max_w=140, max_h=95)
    figure(prepare_shot("register.png"), "<그림 6> 회원가입 화면", max_w=140, max_h=95)

    p("로그인 후 #lobby에 자동 입장하며, 좌측에 프로필·채팅방·접속자, 우측에 "
      "방 헤더·채팅·입력·파일 전송 패널이 배치된다. 채팅 태그는 시간, 닉네임, "
      "시스템, 귓속말, 파일, 이모트를 색으로 구분한다.")
    figure(prepare_shot("chat.png"), "<그림 7> 채팅 화면 (Win95 테마)", max_w=140, max_h=95)
    figure(prepare_shot("chat-crt.png"), "<그림 8> CRT 테마", max_w=140, max_h=95)
    figure(prepare_shot("chat-amber.png"), "<그림 9> Amber 테마", max_w=140, max_h=95)

    figure(prepare_shot("create-room.png"), "<그림 10> 채팅방 만들기", max_w=140, max_h=95)
    figure(prepare_shot("profile.png"), "<그림 11> 프로필 편집", max_w=140, max_h=95)

    figure(prepare_shot("members.png"), "<그림 12> 채팅방 멤버 목록", max_w=140, max_h=95)
    figure(prepare_shot("motd.png"), "<그림 13> MOTD(오늘의 메시지)", max_w=140, max_h=95)

    p("파일은 [FILE] 버튼으로 선택하고, 전송 패널에서 진행률/완료 상태를 확인한다. "
      "[파일함]에서는 방별 파일 목록과 업로더/크기/시간을 보고 [받기]로 다운로드한다.")
    figure(prepare_shot("file-upload.png"), "<그림 14> 파일 업로드와 전송 패널", max_w=140, max_h=95)
    figure(prepare_shot("file-box.png"), "<그림 15> 파일함", max_w=140, max_h=95)

    h3("이벤트/스레드 처리")
    bullets([
        "접속 스레드: getaddrinfo/connect 후 수신 스레드 시작, LOGIN/REGISTER 전송",
        "수신 스레드: 프레임 파싱 → g_idle_add()로 UI 이벤트 전달",
        "업로드 스레드: SHA-256 계산, 64KB 청크 전송, 진행률 이벤트",
        "send_lock: 한 클라이언트에 대한 프레임 경계 보장",
        "transfer->lock: 진행률(done) 보호, atomic cancel",
    ])

    # -----------------------------------------------------------------------
    # 4.7 구현
    # -----------------------------------------------------------------------
    h2("4.7 구현")
    p("구현은 공통, 서버, 클라이언트의 3개 디렉터리로 나누었다. 전체 소스 규모는 "
      "다음과 같으며, 1,000~10,000줄 제한을 만족한다.")

    table(["구분 (줄 수)", "주요 내용"], [
        ("include/*.h (약 811줄)", "공통 상수/모델/API"),
        ("src/common/* (약 1,102줄)", "프레임, SHA-256/PBKDF2, 유틸, 로그"),
        ("src/server/* (약 4,009줄)", "설정, DB, 세션, 파일, 봇, 관리자"),
        ("src/client/* (약 3,434줄)", "GTK UI, 네트워크, 파일, 테마"),
        ("합계 9,356줄", "주석/공백 포함, wc -l 기준"),
    ], cap="<표 11> 모듈별 소스 규모")

    h3("핵심 코드 1: 프레임 헤더")
    code_block([
        "uint8_t header[8];",
        "uint32_t len = htonl((uint32_t)payload->len);",
        "header[0] = type;",
        "header[1] = 0; header[2] = 0; header[3] = 0;",
        "memcpy(header + 4, &len, sizeof(len));",
        "write_full(fd, header, sizeof(header));",
        "write_full(fd, payload->data, payload->len);",
    ])
    h3("핵심 코드 2: PBKDF2 비밀번호")
    code_block([
        "uint8_t out[32];",
        "PKCS5_PBKDF2_HMAC(password, (int)strlen(password),",
        "                  salt, 16, 120000, EVP_sha256(),",
        "                  (int)sizeof(out), out);",
        "rt_hex_encode(out, sizeof(out), hash_hex, RT_SHA256_HEX);",
    ])
    h3("핵심 코드 3: 파일 청크")
    code_block([
        "rt_pb_add_u32(&b, transfer_id);",
        "rt_pb_add_u64(&b, offset);",
        "rt_pb_add_u32(&b, data_len);",
        "rt_pb_add_bytes(&b, data, data_len);",
        "rt_send_frame(fd, RT_S2C_FILE_CHUNK, &b);",
    ])

    h3("빌드 및 실행")
    code_block([
        "sudo apt install -y build-essential pkg-config \\",
        "    libgtk-4-dev libsqlite3-dev libssl-dev",
        "make",
        "./build/retrotalk-server",
        "./build/retrotalk-client",
        "make test",
    ])

    pagebreak()

    # -----------------------------------------------------------------------
    # 4.8 코드 레벨 구현 상세
    # -----------------------------------------------------------------------
    h2("4.8 코드 레벨 구현 상세")
    p("4.7이 모듈 규모와 대표 코드를 요약했다면, 4.8은 실제 제어 흐름과 동시성 "
      "불변식, 오류 경로를 코드 단위로 설명한다. 아래 인용은 실제 소스에서 "
      "발췌했으며, 설명을 위해 일부 반복·오류 처리 코드는 ...로 축약했다.")
    bullets([
        "서버 수명주기: rt_server_run(), rt_client_thread() — src/server/server.c",
        "프레임 계층: rt_send_frame(), rt_recv_frame() — src/common/protocol.c",
        "세션/인증: rt_session_handle(), handle_login() — src/server/session.c",
        "영속화: rt_db_open(), rt_db_register(), rt_db_login() — src/server/db.c",
        "파일 전송: rt_files_upload_*(), download_thread() — src/server/files.c",
        "클라이언트 이벤트: rt_client_send_frame(), reader_thread() — src/client/net.c",
        "UI 전송 처리: upload_thread(), RT_S2C_FILE_DONE — src/client/ui_files.c",
    ])

    h3("4.8.1 서버 수명주기와 accept 루프")
    p("서버는 main()에서 설정·DB·파일 디렉터리를 초기화한 뒤 rt_server_run()으로 "
      "진입한다. accept 루프는 listen 소켓과 wake pipe를 poll()로 함께 감시하고, "
      "연결이 들어오면 클라이언트 객체와 전용 pthread를 만든다. wake pipe는 관리자 "
      "콘솔의 shutdown 명령이 1초 poll 타임아웃을 기다리지 않고 즉시 루프를 깨우기 "
      "위한 장치다.")
    code_block([
        "while (atomic_load(&s->running)) {",
        "    struct pollfd pfds[2] = {",
        "        { .fd = s->listen_fd,   .events = POLLIN },",
        "        { .fd = s->wake_pipe[0], .events = POLLIN },",
        "    };",
        "    int pr = poll(pfds, 2, 1000);",
        "    if (pr <= 0) continue;",
        "    if (pfds[1].revents & POLLIN) break;   /* shutdown wake */",
        "    int fd = accept(s->listen_fd, ...);",
        "    ...",
        "    pthread_create(&c->thread, NULL, rt_client_thread, c);",
        "    pthread_detach(c->thread);",
        "}",
    ])
    p("accept 이후에는 최대 클라이언트 수(64)를 확인하고, TCP_NODELAY, "
      "SO_KEEPALIVE, 수신 5초·송신 10초 타임아웃을 설정한다. 클라이언트마다 "
      "rt_client_t를 할당하고 clients 연결 리스트에 넣은 뒤 스레드를 detach한다. "
      "따라서 메인 스레드는 accept와 종료 신호만 담당하고, 실제 프레임 처리는 "
      "클라이언트별 스레드가 독립적으로 수행한다.")

    h3("4.8.2 세션 스레드와 참조 카운트")
    p("클라이언트 스레드는 rt_recv_frame()이 반환한 프레임을 "
      "rt_session_handle()로 넘기는 단순한 루프다. 수신 타임아웃은 오류가 아니라 "
      "'현재 데이터 없음'을 의미하므로, 마지막 활동 시간과 180초 idle 제한을 "
      "비교해 연결을 유지할지 결정한다.")
    code_block([
        "while (atomic_load(&s->running) && !atomic_load(&c->closing)) {",
        "    int rc = rt_recv_frame(c->fd, &type, &payload, &len);",
        "    if (rc == RT_RECV_TIMEOUT) {",
        "        if (time(NULL) - c->last_active > RT_IDLE_TIMEOUT) break;",
        "        continue;",
        "    }",
        "    if (rc != RT_RECV_OK) break;",
        "    c->last_active = time(NULL);",
        "    rt_session_handle(c, type, payload, len);",
        "}",
    ])
    p("클라이언트 객체는 clients 리스트가 1개의 참조를 가지고, 파일 다운로드 "
      "스레드가 작업을 시작할 때 rt_client_ref()로 추가 참조를 얻는다. 마지막 "
      "참조가 해제될 때만 fd를 닫고 send_lock과 객체를 파괴하므로, 세션 스레드와 "
      "다운로드 스레드가 동시에 종료되어도 use-after-free가 발생하지 않는다.")
    code_block([
        "rt_client_t *rt_client_ref(rt_client_t *c) {",
        "    atomic_fetch_add(&c->refcount, 1);",
        "    return c;",
        "}",
        "void rt_client_unref(rt_client_t *c) {",
        "    if (atomic_fetch_sub(&c->refcount, 1) == 1) {",
        "        if (c->fd >= 0) close(c->fd);",
        "        pthread_mutex_destroy(&c->send_lock);",
        "        free(c);",
        "    }",
        "}",
    ])
    p("연결 종료 시에는 closing 플래그를 세우고 shutdown(fd, SHUT_RDWR)로 블로킹된 "
      "recv를 깨운 뒤, clients 리스트에서 제거하고 퇴장 시스템 메시지와 파일 업로드 "
      "정리를 수행한다.")

    h3("4.8.3 인증과 SQLite 영속화")
    p("DB는 SQLite3 단일 연결을 사용하되 SQLITE_OPEN_FULLMUTEX로 스레드 안전성을 "
      "확보하고, WAL·foreign_keys·5초 busy_timeout을 설정한다. 모든 쿼리는 "
      "db->lock으로 직렬화하며 prepared statement를 사용해 값과 SQL을 분리한다.")
    code_block([
        "sqlite3_open_v2(path, &db->db,",
        "    SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE |",
        "    SQLITE_OPEN_FULLMUTEX, NULL);",
        "sqlite3_busy_timeout(db->db, 5000);",
        "sqlite3_exec(db->db, \"PRAGMA journal_mode=WAL;\"",
        "             \"PRAGMA foreign_keys=ON;\", NULL, NULL, NULL);",
    ])
    p("회원가입은 16바이트 랜덤 솔트와 PBKDF2-HMAC-SHA256 120,000회로 비밀번호를 "
      "해시하고, 로그인 검증은 CRYPTO_memcmp() 기반 상수 시간 비교를 사용한다. "
      "같은 계정이 이미 접속해 있으면 기존 세션에 KICKED를 보내고 shutdown하여 "
      "새 세션으로 교체한다.")
    code_block([
        "if (rt_db_login(&s->db, user, pass, &u, err, sizeof(err)) != 0) {",
        "    rt_client_send_error(c, RT_ERR_AUTH, err);",
        "    return;",
        "}",
        "rt_client_t *old = rt_server_find_client(s, u.id);",
        "if (old && old != c) {",
        "    rt_client_send_fields(old, RT_S2C_KICKED, why, 1);",
        "    atomic_store(&old->closing, 1);",
        "    shutdown(old->fd, SHUT_RDWR);",
        "}",
        "rt_client_unref(old);",
    ])

    h3("4.8.4 프레임 경계와 부분 입출력 처리")
    p("TCP는 메시지 경계를 보장하지 않으므로, 프레임 계층은 8바이트 헤더를 먼저 "
      "읽고 length 필드만큼 payload를 추가로 읽는다. read_full()/write_full()은 "
      "EINTR과 부분 송수신을 루프로 처리하며, 수신 타임아웃은 정상적인 이벤트로 "
      "구분한다.")
    code_block([
        "ssize_t n = recv(fd, p + off, len - off, 0);",
        "if (n == 0) return 0;",
        "if (n < 0) {",
        "    if (errno == EINTR) continue;",
        "    if (errno == EAGAIN || errno == EWOULDBLOCK)",
        "        return off == 0 ? 2 : -1;",
        "    return -1;",
        "}",
        "off += (size_t)n;",
    ])
    p("payload 길이는 malloc() 전에 RT_MAX_FRAME(1MiB)과 비교해 검증하고, 필드 "
      "파싱은 최대 RT_MAX_FIELDS(2,048)개로 제한한다. 제어 프레임은 NUL 구분 "
      "UTF-8 필드, 파일 청크는 [u32 tid][u64 offset][u32 len][data]의 바이너리 "
      "헤더를 사용한다. 서버의 rt_client_send()와 클라이언트의 "
      "rt_client_send_frame()은 send_lock으로 한 프레임의 원자적 기록을 보장한다.")
    code_block([
        "uint32_t nlen;",
        "memcpy(&nlen, header + 4, sizeof(nlen));",
        "nlen = ntohl(nlen);",
        "if (nlen > RT_MAX_FRAME) return RT_RECV_ERROR;",
        "uint8_t *buf = malloc((size_t)nlen + 1);",
    ])

    h3("4.8.5 업로드 상태 머신과 증분 SHA-256")
    p("업로드는 FILE_UPLOAD_BEGIN → FILE_UPLOAD_CHUNK × N → FILE_UPLOAD_END의 "
      "3단계 상태 머신이다. BEGIN에서 방 멤버십, 파일명, 크기(100MB), SHA-256 "
      "형식을 검증하고, (user_id, transfer_id)별로 하나의 rt_upload_t만 허용한다. "
      "임시 파일은 서버 파일 디렉터리에 O_CREAT|O_WRONLY|O_TRUNC로 만들고, "
      "SHA-256 컨텍스트를 함께 초기화한다.")
    code_block([
        "if (offset != u->received || data_len > u->size - u->received) {",
        "    upload_remove_locked(s, u, 1);",
        "    rt_client_send_error(c, RT_ERR_FILE, \"offset 오류\");",
        "    return;",
        "}",
        "write_full(u->fd, data, data_len);",
        "rt_sha256_update(&u->sha, data, data_len);",
        "u->received += data_len;",
    ])
    p("CHUNK는 offset이 현재 수신 위치와 정확히 일치할 때만 기록하고, 청크마다 "
      "SHA-256을 갱신한다. 1MB 단위로 FILE_PROGRESS를 보내 진행률을 갱신하며, "
      "쓰기·해시 오류가 나면 임시 파일을 삭제하고 업로드 상태를 제거한다. END에서는 "
      "전체 크기와 증분 해시를 확인하고, 상수 시간 비교로 클라이언트가 보낸 "
      "SHA-256과 일치할 때만 files/messages에 등록한다.")
    code_block([
        "if (u->received != u->size) { ... }",
        "rt_sha256_finish(&u->sha, sha);",
        "if (!rt_constant_time_eq(sha, u->expected_sha, 64)) { ... }",
        "rt_db_add_file(&s->db, ...);",
        "rt_db_insert_message(&s->db, ...);",
        "rt_server_broadcast_chat(s, room_id, &m);",
        "rt_client_send_fields(c, RT_S2C_FILE_DONE, done, 3);",
    ])

    h3("4.8.6 다운로드/이어받기 상태 머신")
    p("다운로드는 요청별 detached thread가 담당한다. 서버는 FILE_READY에 파일 "
      "크기·SHA-256·시작 offset을 담아 보내고, lseek()로 해당 위치로 이동한 뒤 "
      "64KB 청크를 순서대로 전송한다. 전송 중에는 closing 플래그와 cancel 목록을 "
      "확인해 중단 요청을 즉시 반영한다.")
    code_block([
        "if (lseek(fd, (off_t)job->offset, SEEK_SET) < 0) { ... }",
        "while (offset < job->size) {",
        "    if (atomic_load(&c->closing) ||",
        "        download_cancelled(s, c->user_id, job->transfer_id)) {",
        "        ok = 0; break;",
        "    }",
        "    ssize_t n = read(fd, buf, want);",
        "    ...",
        "    rt_client_send(c, RT_S2C_FILE_CHUNK, &b);",
        "    offset += (uint64_t)n;",
        "}",
        "if (ok && offset == job->size)",
        "    rt_client_send_fields(c, RT_S2C_FILE_DONE, done, 3);",
    ])
    p("클라이언트는 저장 경로의 .part 파일 크기를 offset으로 사용해 이어받기를 "
      "시작한다. FILE_DONE을 받으면 .part 전체의 SHA-256을 계산해 서버 값과 "
      "비교하고, 일치할 때만 rename(.part, final)으로 최종 파일을 만든다. "
      "불일치 시에는 .part를 보존해 재시도·검증이 가능하도록 했다.")
    code_block([
        "int ok = (rt_sha256_file(t->part_path, actual) == 0) &&",
        "         (strcmp(actual, t->sha256) == 0);",
        "if (ok && rename(t->part_path, t->path) == 0) { ... }",
        "else { t->failed = 1; /* .part 보존 */ }",
    ])

    h3("4.8.7 GTK4 이벤트 브리지와 송신 직렬화")
    p("네트워크 수신 스레드는 GTK 위젯을 직접 건드리지 않는다. 프레임을 읽으면 "
      "rt_net_event_t를 힙에 만들고 g_idle_add()로 메인 루프에 전달한다. 실제 "
      "위젯 갱신은 메인 스레드의 rt_net_event_cb()에서만 일어나므로 GTK의 "
      "스레드 안전 규칙을 지킨다.")
    code_block([
        "static void post_event(rt_app_t *app, rt_net_event_kind_t kind, ...) {",
        "    rt_net_event_t *ev = g_new0(rt_net_event_t, 1);",
        "    ev->kind = kind;",
        "    ev->app = app;",
        "    g_idle_add(rt_net_event_cb, ev);",
        "}",
        "int rc = rt_recv_frame(app->fd, &type, &payload, &len);",
        "if (rc != RT_RECV_OK) break;",
        "rt_net_event_t *ev = g_new0(rt_net_event_t, 1);",
        "ev->kind = RT_NET_FRAME;",
        "ev->payload = payload;",
        "g_idle_add(rt_net_event_cb, ev);",
    ])
    p("UI 스레드와 업로드 스레드가 동시에 프레임을 보낼 수 있으므로, "
      "rt_client_send_frame()은 app->send_lock 안에서 fd와 connected 상태를 "
      "확인하고 rt_send_frame()을 호출한다. 업로드 스레드는 GThread로 실행되며 "
      "진행률을 RT_NET_TRANSFER_UPDATE 이벤트로 메인 루프에 전달한다.")
    code_block([
        "pthread_mutex_lock(&app->send_lock);",
        "int fd = app->fd;",
        "if (fd >= 0 && atomic_load(&app->connected))",
        "    rc = rt_send_frame(fd, type, payload);",
        "pthread_mutex_unlock(&app->send_lock);",
    ])

    h3("4.8.8 구현 불변식 요약")
    bullets([
        "프레임 경계: 한 프레임은 send_lock 안에서만 기록하고, 수신은 length를 먼저 검증한다.",
        "스레드 수명: clients 리스트 1개 + 다운로드 작업 1개의 참조를 세고, 0에서만 객체를 해제한다.",
        "파일 무결성: 업로드 offset은 단조 증가하며, 청크 SHA-256 누적값과 전체 해시를 상수 시간 비교한다.",
        "DB 일관성: 단일 SQLite 연결 + db->lock + WAL/foreign_keys/busy_timeout으로 동시 접근을 보호한다.",
        "종료 처리: wake pipe, closing 플래그, shutdown(fd)로 블로킹 I/O를 깨우고 detach 스레드를 정리한다.",
        "자원 상한: frame 1MiB, fields 2,048, chunk 64KiB, file 100MB, clients 64, idle 180초.",
    ])

    pagebreak()

    # -----------------------------------------------------------------------
    # 5. 프로젝트 결과
    # -----------------------------------------------------------------------
    h1("5. 프로젝트 결과")

    h2("5.1 프로젝트 구현 내용")
    p("필수 요구사항 4개와 차별화 기능을 모두 구현했고, 기능별 구현 내용과 실제 "
      "실행 화면을 함께 정리했다. 먼저 서버 콘솔 실행 화면을 보이고, 이어서 각 "
      "기능의 구현 방식과 실행 증적을 표로 요약한다.")
    p("서버는 실행 시 배너와 콘솔 명령 안내를 출력하고, users/rooms/stats/motd/"
      "kick/ban/shutdown 명령을 제공한다.")
    figure(prepare_terminal("server-console.png"),
           "<그림 16> 서버 콘솔 실행 화면", max_w=135, max_h=60)
    p("표 12는 각 기능의 구현 방식과 실행 증적을 요약한 것이다.")
    table(["구분 · 기능", "구현 방식 · 실행 결과"], [
        ("필수 · 회원가입/로그인", "PBKDF2-SHA256(120k), UNIQUE, 오류 처리 — 그림 5·6·18·19"),
        ("필수 · 채팅방 생성/입장", "rooms/room_members, owner 입장, 비밀번호 — 그림 10·12·20"),
        ("필수 · 1:N 채팅/히스토리", "messages, HISTORY 50, unread/read — 그림 7·12"),
        ("필수 · GTK4 GUI", "GtkStack/Paned/TextView, 4개 화면 — 그림 5~15"),
        ("필수 · 파일 업로드/다운로드", "UPLOAD/DOWNLOAD, 진행률·파일함 — 그림 14·15·21"),
        ("시그니처 · 이어받기/SHA-256", ".part+offset, 전체 체크섬 — 그림 17, 표 13"),
        ("시그니처 · 레트로 테마", "GtkCssProvider, Ctrl+T — 그림 8·9"),
        ("차별화 · 봇/넛지/타이핑", "RetroBot, NUDGE, TYPING, READ — 그림 22~24"),
        ("관리 · 관리자 콘솔", "users/rooms/stats/motd/kick — 그림 16"),
    ], cap="<표 12> 기능별 구현 내용과 실행 결과", size=8.0)

    h3("5.1.1 전체 테스트 결과")
    p("단위 테스트 3종과 실제 서버를 기동하는 통합 테스트를 수행했다. 통합 "
      "테스트는 임시 DB/파일 디렉터리를 만들고, 실제 TCP 클라이언트로 회원가입부터 "
      "파일 이어받기까지 검증한다.")
    figure(prepare_terminal("test-results.png"),
           "<그림 17> make test 실행 결과", max_w=145, max_h=95)

    table(["테스트", "검증 내용 · 결과"], [
        ("test_protocol", "프레임/필드/파일 청크 직렬화, 600개 필드 — PASS"),
        ("test_crypto", "SHA-256 표준 벡터, PBKDF2, hex, 파일 해시 — PASS"),
        ("test_db", "회원/로그인/방/메시지/파일/차단/읽음 — PASS"),
        ("integration", "회원가입, 방, 채팅, 타이핑, 넛지, 귓속말, 봇, 프로필 — PASS"),
        ("integration", "300KB 파일 업로드/다운로드, 100KB 중단 후 이어받기 — PASS"),
        ("integration", "전체 파일 SHA-256 일치, 관리자 권한 — PASS"),
    ], cap="<표 13> 테스트 결과")

    p("통합 테스트의 파일 검증은 300KB+ 난수 파일을 업로드한 뒤, 다운로드 중 "
      "100KB 지점에서 취소하고, .part 크기를 offset으로 다시 요청하여 전체 "
      "SHA-256이 일치하는지 확인하는 방식이다. 이 과정에서 서버의 FILE_READY, "
      "FILE_CHUNK, FILE_DONE과 클라이언트의 offset 계산, 체크섬 검증이 함께 "
      "검증된다.")

    h3("5.1.2 회원가입/로그인")
    p("회원가입은 아이디(3~31자), 비밀번호(4~64자), 닉네임을 입력받고 중복 아이디를 "
      "검사한 뒤 PBKDF2-HMAC-SHA256(120,000회, 16바이트 랜덤 솔트)으로 비밀번호를 "
      "저장한다. 가입 성공 시 자동으로 로그인되어 #lobby로 이동한다. 로그인은 "
      "저장된 솔트/해시를 이용해 비밀번호를 검증하고, 차단 계정 여부를 확인한 뒤 "
      "세션을 시작한다. 같은 계정의 기존 접속이 있으면 새 접속으로 교체한다.")
    p("잘못된 비밀번호와 중복 아이디는 서버가 ERROR 프레임으로 알려주고, "
      "클라이언트는 연결을 유지한 채 로그인/회원가입 화면에 오류 메시지를 표시한다. "
      "아래 두 화면은 실제 오류 처리 결과이다.")
    figure(prepare_shot("login-error.png"), "<그림 18> 잘못된 비밀번호 로그인 오류",
           max_w=125, max_h=72)
    figure(prepare_shot("register-error.png"), "<그림 19> 중복 ID 회원가입 오류",
           max_w=125, max_h=72)

    h3("5.1.3 채팅방 구성")
    p("채팅방은 공개방과 비공개방으로 나뉜다. 방을 만들면 생성자가 자동으로 "
      "owner가 되어 room_members에 등록되고, 공개방은 누구나 입장할 수 있으며 "
      "비공개방은 4자 이상의 비밀번호를 검증한다. 방 입장/퇴장 시 시스템 메시지가 "
      "방 멤버에게 브로드캐스트되고, 방 목록에는 멤버 수와 안 읽은 메시지 수가 "
      "표시된다. 아래는 새로 만든 #retro 방에 입장해 메시지를 보낸 실제 화면이다.")
    figure(prepare_shot("retro-room.png"), "<그림 20> #retro 방 입장과 채팅",
           max_w=130, max_h=82)
    p("방 생성 화면은 그림 10, 방 멤버 목록은 그림 12에서 확인할 수 있다. "
      "방 이름/주제/공개 여부/비밀번호를 입력하고, 생성 후에는 방 목록과 헤더의 "
      "멤버 수가 즉시 갱신된다.")

    h3("5.1.4 1:N 채팅과 히스토리")
    p("채팅 메시지는 messages 테이블에 저장되고, 서버가 같은 방의 모든 온라인 "
      "멤버에게 CHAT 프레임을 브로드캐스트한다. 클라이언트는 방에 입장할 때 "
      "HISTORY로 최근 50개 메시지를 받아 이전 대화를 복원하고, 현재 방의 메시지를 "
      "읽으면 READ로 last_read_id를 갱신한다. 방 목록의 unread 배지와 채팅 상단의 "
      "'읽음: 사용자 (message #)' 표시가 이 상태를 보여준다. 사용자/방/멤버 목록은 "
      "USER_LIST, ROOM_LIST, ROOM_USERS로 각각 갱신된다. 실행 화면은 그림 7(채팅), "
      "그림 12(멤버 목록), 그림 20(#retro 히스토리)에 포함되어 있다.")

    h3("5.1.5 GTK4 GUI")
    p("GUI는 GtkApplicationWindow 위에 GtkStack(로그인/채팅), GtkPaned(사이드바/"
      "채팅), GtkTextView(채팅), GtkListBox(방/사용자/파일/전송), GtkProgressBar"
      "(전송)를 조합해 구성했다. 로그인/회원가입은 그림 5·6, 로비/채팅은 그림 7, "
      "테마는 그림 8·9, 파일함은 그림 15에서 확인할 수 있다. 위젯은 GTK 메인 "
      "스레드에서만 접근하고, 네트워크 수신 스레드는 g_idle_add()로 UI 이벤트를 "
      "전달한다.")

    h3("5.1.6 파일 업로드/다운로드")
    p("파일은 [FILE] 버튼으로 선택한다. 클라이언트는 파일 SHA-256을 계산해 "
      "FILE_UPLOAD_BEGIN에 담고, 64KB 청크를 FILE_UPLOAD_CHUNK로 전송한 뒤 "
      "FILE_UPLOAD_END로 마무리한다. 서버는 전체 SHA-256을 검증한 후 files/"
      "messages에 저장하고, 방에 파일 메시지와 FILE_LIST를 브로드캐스트한다. "
      "전송 패널은 진행률과 완료 상태를 보여주며, 파일함에서는 업로더/크기/시간을 "
      "확인하고 [받기]로 다운로드한다.")
    p("다운로드 시 저장 위치를 선택하면 FILE_DOWNLOAD가 시작되고, 서버는 "
      "FILE_READY → FILE_CHUNK × N → FILE_DONE 순서로 전송한다. 아래는 [받기] 후 "
      "저장 대화상자가 열린 실제 화면이다. 저장을 누르면 .part 파일에 기록한 뒤 "
      "전체 SHA-256을 검증하고 최종 파일로 rename한다.")
    figure(prepare_shot("file-save.png"), "<그림 21> 파일 다운로드 저장 대화상자",
           max_w=120, max_h=74)
    p("업로드 완료/전송 패널은 그림 14, 파일함은 그림 15에서 확인할 수 있다.")

    h3("5.1.7 이어받기와 SHA-256")
    p("다운로드 중 취소하면 .part 파일을 남기고, 다시 요청할 때 .part 크기를 "
      "offset으로 보내 그 위치부터 이어받는다. 완료 시 전체 파일의 SHA-256을 "
      "계산해 서버가 보낸 값과 비교하고, 일치할 때만 최종 파일로 rename한다. "
      "통합 테스트는 300KB+ 파일을 100KB 지점에서 중단한 뒤 이어받아 전체 "
      "SHA-256이 일치하는지 검증했고, 결과는 그림 17과 표 13에 포함되어 있다.")

    h3("5.1.8 레트로 테마")
    p("Win95/CRT/Amber 3개 테마를 GtkCssProvider로 구현했고, window의 CSS class를 "
      "교체해 즉시 전환한다. Win95는 회색 베벨과 네이비 타이틀, CRT는 검정/녹색 "
      "모니터, Amber는 갈색/호박색 터미널 감성을 재현했다. Ctrl+T 또는 [테마] "
      "버튼으로 전환하며, 실제 화면은 그림 8(CRT)·그림 9(Amber)에 있다.")

    h3("5.1.9 RetroBot, 넛지, 타이핑/읽음")
    p("RetroBot은 서버에 내장된 봇으로 /help, /time, /roll, /8ball, /joke, /who, "
      "/motd 명령을 처리한다. 아래는 #lobby에서 /help를 입력했을 때 RetroBot이 "
      "명령 목록을 응답한 실제 화면이다.")
    figure(prepare_shot("retrobot.png"), "<그림 22> RetroBot /help 응답",
           max_w=105, max_h=64)
    p("타이핑 표시는 입력 중 이벤트를 2초에 한 번만 보내고, 같은 방의 다른 "
      "사용자에게 '닉네임님이 입력 중...'으로 표시한다. 넛지는 10초 쿨다운을 두고, "
      "수신자의 채팅 영역을 노란색/빨간색으로 깜빡인 뒤 시스템 메시지를 남긴다. "
      "읽음 표시는 READ_STATE로 방 멤버에게 전달되어 채팅 상단에 표시된다.")
    figure(prepare_shot("typing.png"), "<그림 23> 타이핑 표시",
           max_w=125, max_h=78)
    figure(prepare_shot("nudge.png"), "<그림 24> 넛지 플래시와 시스템 메시지",
           max_w=125, max_h=78)

    h3("5.1.10 관리자 콘솔")
    p("서버 콘솔은 users, rooms, stats, motd, kick, ban, unban, shutdown 명령을 "
      "제공한다. admin 아이디로 가입한 계정은 관리자 역할을 받아 /motd, /kick, "
      "/ban, /unban, /shutdown 명령도 사용할 수 있다. 그림 16은 stats/users/rooms "
      "명령을 실행한 실제 콘솔 화면이며, 킥/차단 시 대상 클라이언트에 KICKED를 "
      "보내고 DB의 banned 상태를 갱신한다.")

    h3("5.1.11 시연 시나리오")
    bullets([
        "서버 실행 → 클라이언트 3개 실행 → alice/bob/carol 회원가입 또는 로그인",
        "#lobby 채팅, /help로 RetroBot 호출, /roll 2d6, /8ball 질문",
        "retro 방 생성 → bob 입장 → 채팅, 타이핑/읽음 표시 확인",
        "alice가 파일 업로드 → bob이 파일함에서 다운로드 → 중단/재개 → SHA-256 확인",
        "Ctrl+T로 Win95/CRT/Amber 전환, 넛지/귓속말/프로필/멤버/MOTD 확인",
        "관리자 콘솔에서 stats/users/rooms/motd/kick/shutdown",
    ])

    h2("5.2 프로젝트 완성도 평가")
    p("가장 잘한 점은 필수 요구사항을 모두 충족하면서 파일 전송을 ‘청크 + "
      "이어받기 + SHA-256’으로 깊게 구현한 것이다. 과제의 ‘FTP 등을 참고’ 요구를 "
      "실제 프로토콜 설계와 테스트로 연결했고, 서버/클라이언트/DB/파일 전송을 "
      "모듈로 분리해 유지보수성과 테스트 가능성을 확보했다. 90년대 감성 테마와 "
      "봇/넛지는 시연의 재미와 창의성을 높였다.")
    p("자체 평가는 100점 만점에 95점이다. 필수/시그니처 기능의 완성도, 실제 서버를 "
      "기동하는 테스트, 코드 레벨 문서화, 시연 화면의 완성도를 기준으로 높게 "
      "평가했다.")

    h2("5.3 일정 계획 평가")
    table(["주차", "계획 → 실제 수행"], [
        ("11주", "주제/요구사항/프로토콜/DB/화면 설계 → 프로토콜·스키마·와이어프레임 확정, 모듈 뼈대"),
        ("12주", "회원/방/채팅/DB, 로그인/로비 UI → 세션/DB/브로드캐스트, GTK 로그인/채팅"),
        ("13주", "파일 업로드/다운로드/진행률 → 파일 전송, SHA-256, 파일함, 전송 패널"),
        ("14주", "이어받기/체크섬/테마/봇/관리자, 테스트 → 이어받기/테마/봇/관리자, 단위/통합 테스트"),
        ("15주", "보고서/시연/문서 → README/PROTOCOL/ARCHITECTURE/REPORT, 스크린샷"),
    ], cap="<표 14> 일정 계획과 실제 수행")
    p("핵심 기능 달성도는 100%, 부가 기능은 90%, 문서는 100%로 평가한다. GTK4 "
      "파일 다이얼로그 API 변경, 프로토콜 필드 상한(64→2,048), ROOM_USERS count "
      "인덱스 버그로 디버깅 시간이 추가되었지만, 스트레치 기능(봇/테마)까지 "
      "확보했다.")

    h2("5.4 역할 수행 평가")
    table(["팀원", "담당 · 수행 내용"], [
        ("류동엽 (20223154)", "서버/프로토콜/DB/파일 — TCP 서버, 프레임 프로토콜, SQLite, 세션/방/브로드캐스트, 파일 전송/이어받기, 통합 테스트"),
        ("강동우 (20223080)", "GTK 클라이언트/UI/테마/문서 — GTK4 화면, 로그인/채팅/파일함/다이얼로그, 테마, 스크린샷/README/보고서"),
        ("공동", "통합/시험/문서 — 서버-클라이언트 연동, 시나리오 테스트, 버그 수정, 문서 검토"),
    ], cap="<표 15> 역할 분담")
    p("GitHub에 기능 단위 커밋을 남기고, 팀원을 collaborator(write)로 초대했다. "
      "실제 수행 과정에서 역할이 달라졌다면 각자 커밋/회의록에 맞게 수정하는 것이 "
      "좋다. 팀웍 평가를 위해 팀원이 초대를 수락한 뒤 작은 문서/테스트 커밋이나 "
      "PR을 남기는 것을 권장한다.")

    h2("5.5 위험 처리")
    table(["위험", "영향 → 대응/결과"], [
        ("GtkFileChooserNative 제거", "파일 선택 UI 컴파일 실패 → GTK 4.10+ GtkFileDialog 비동기 API로 구현, README에 버전 명시"),
        ("프로토콜 필드 상한 64", "히스토리 파싱 실패, 채팅 기록 누락 → RT_MAX_FIELDS를 2,048로 확장, 600필드 단위 테스트"),
        ("ROOM_USERS count 인덱스", "멤버 목록에 1명만 표시 → room_scope일 때 count를 field[1]에서 읽도록 수정, 멤버 3명 확인"),
        ("시드 클라이언트 RST", "프레임 처리 전 종료로 메시지 유실 → 전송 후 1.5초 대기, 서버 처리 시간 확보"),
        ("Xvfb windowclose BadDrawable", "다이얼로그 캡처 중 클라이언트 종료 → 다이얼로그별로 클라이언트를 새로 실행"),
        ("파일 이어받기 offset/체크섬", "파일 손상/불일치 → .part + offset + 전체 SHA-256, 100KB 중단/재개 통합 테스트"),
        ("서버 종료/스레드 정리", "자원 누수/크래시 → wake pipe, shutdown, refcount, 3초 대기"),
        ("범위 팽창", "일정 지연 → 필수/시그니처/스트레치 구분, 음성/영상/E2E 제외"),
    ], cap="<표 16> 위험 처리")

    # -----------------------------------------------------------------------
    # 6. 소감
    # -----------------------------------------------------------------------
    h1("6. 소감")

    h2("류동엽")
    p("소켓 채팅을 ‘돌아가는 예제’에서 ‘테스트 가능한 프로토콜과 파일 전송’으로 "
      "확장하면서, 프레임 경계·스레드 안전성·체크섬 같은 시스템 프로그래밍의 "
      "기본이 얼마나 중요한지 체감했다. 특히 300KB 파일을 중간에 끊고 이어받아 "
      "SHA-256이 일치했을 때의 안도감은 잊기 어렵다. 90년대 감성이라는 콘셉트 "
      "덕분에 딱딱한 주제를 끝까지 즐겁게 끌고 갈 수 있었다.")

    h2("강동우")
    p("GTK4의 CSS와 위젯을 다루면서 ‘예쁜 UI’와 ‘스레드 안전한 UI’가 다르다는 "
      "점을 배웠다. 네트워크 스레드에서 위젯을 직접 만지지 않고 g_idle_add()로 "
      "넘기는 구조, 진행률/상태를 사용자에게 보여주는 방법, 테마 전환의 재미를 "
      "경험했다. 팀원과 프로토콜/화면을 맞춰 가는 과정 자체가 좋은 협업 "
      "연습이었다.")

    h2("공통")
    p("이번 프로젝트는 ‘작지만 끝까지 동작하는 메신저’를 목표로 했고, 그 목표는 "
      "달성했다고 생각한다. 설계부터 테스트·문서화까지 팀원이 함께 완성하면서, "
      "기능 구현뿐 아니라 협업과 검증의 중요성을 배운 값진 경험이었다.")

    # -----------------------------------------------------------------------
    # 참고문헌 / 부록
    # -----------------------------------------------------------------------
    h1("참고문헌")
    p("[1] GTK Documentation, GTK 4 Reference Manual, https://docs.gtk.org/gtk4/", size=8.5, align="Left", after=0.8)
    p("[2] SQLite Documentation, https://www.sqlite.org/docs.html", size=8.5, align="Left", after=0.8)
    p("[3] OpenSSL Documentation, EVP/PBKDF2/SHA-256, https://docs.openssl.org/", size=8.5, align="Left", after=0.8)
    p("[4] J. Postel, J. Reynolds, RFC 959: File Transfer Protocol, IETF, 1985.", size=8.5, align="Left", after=0.8)
    p("[5] IEEE Std 1003.1, POSIX.1-2017 (pthreads, sockets).", size=8.5, align="Left", after=0.8)
    p("[6] RetroTalk 95 GitHub Repository, https://github.com/gong000000/-2.-GUI-", size=8.5, align="Left", after=0.8)

    h1("부록 A. 빌드/실행")
    code_block([
        "sudo apt install -y build-essential pkg-config \\",
        "    libgtk-4-dev libsqlite3-dev libssl-dev",
        "make",
        "./build/retrotalk-server",
        "./build/retrotalk-client",
    ])
    p("서버는 기본적으로 9090 포트를 사용하며, data/에 SQLite DB와 파일을 "
      "저장한다. admin 아이디로 가입하면 데모용 관리자 권한이 부여된다.")

    h1("부록 B. 테스트")
    code_block([
        "make test",
        "# test_protocol: PASS",
        "# test_crypto: PASS",
        "# test_db: PASS",
        "# integration_test: PASS",
    ])
    p("통합 테스트는 tests/integration_test.py에 있으며, 실제 서버를 임시 DB/파일 "
      "디렉터리로 기동해 회원가입부터 파일 이어받기까지 검증한다.")

    h1("부록 C. 라이선스/GitHub")
    p("본 프로젝트는 MIT License로 배포한다. GitHub 저장소는 "
      "https://github.com/gong000000/-2.-GUI- 이며, LICENSE, README, "
      "docs/PROTOCOL.md, docs/ARCHITECTURE.md, docs/PLAN.md, docs/REPORT_RetroTalk.hwp"
      "를 포함한다.")

except Exception as e:
    print("REPORT GENERATION FAILED:", e)
    raise
finally:
    try:
        print("pages:", hwp.PageCount)
        hwp.save_as(str(HWP_PATH), "HWP")
        print("wrote", HWP_PATH, HWP_PATH.stat().st_size)
    except Exception as e:
        print("HWP SAVE FAILED:", e)
    try:
        hwp.save_as(str(PDF_PATH), "PDF")
        print("wrote", PDF_PATH, PDF_PATH.stat().st_size)
    except Exception as e:
        print("PDF SAVE FAILED:", e)
    try:
        hwp.quit()
    except Exception:
        pass
