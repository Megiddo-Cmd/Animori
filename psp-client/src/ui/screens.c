#include "screens.h"
#include "qrcodegen.h"
#include "render.h"
#include <pspkernel.h>
#include <stdio.h>
#include <string.h>
static const char *tabs[] = {"홈", "탐색", "검색", "보관함", "기록", "설정"};
static const char *genres[] = {"ALL",     "Adventure", "Drama",  "Comedy", "Mystery",
                               "Fantasy", "Music",     "Sci-Fi", "Romance"};
static const char *types[] = {"ALL", "TV", "Movie", "OVA"};
static void poster(struct Anime *a, int x, int y, int w, int h) {
  char p[160];
  const char *name = strrchr(a->poster_url, '/');
  snprintf(p, sizeof p, "assets/%s", name ? name + 1 : "missing.jpg");
  if (render_jpeg(p, x, y, w, h) < 0) {
    render_rect(x, y, w, h, COL_PANEL);
    render_text(x + 5, y + 12, "TEST", COL_PURPLE, w - 8);
  }
}
static void header(struct ScreenState *s) {
  render_rect(0, 0, 480, 31, RGB(16, 22, 40));
  render_rect(12, 8, 15, 15, COL_PURPLE);
  render_text(33, 6, "ANIMORI", COL_TEXT, 135);
  render_text(193, 6, "PSP EDITION", COL_MUTED, 112);
  render_text(335, 6,
              s->busy     ? "연결 중"
              : s->online ? "온라인"
                          : "오프라인",
              s->online ? RGB(138, 219, 186) : COL_MUTED, 96);
  render_rect(451, 8, 14, 14, settings.session[0] ? COL_PURPLE : COL_MUTED);
}
static void footer(struct ScreenState *s) {
  render_rect(0, 243, 480, 29, RGB(18, 25, 44));
  for (int i = 0; i < 6; i++) {
    if (i == s->tab)
      render_rect(i * 80, 243, 80, 3, COL_PURPLE);
    render_text(i * 80 + 12, 249, tabs[i], i == s->tab ? COL_TEXT : COL_MUTED, 68);
  }
  if (s->message[0])
    render_text(12, 224, s->message, COL_PURPLE, 456);
}
static void card(struct ScreenState *s, int index, int x, int y, int w, int h) {
  if (index >= s->filtered_count)
    return;
  struct Anime *a = &anime[s->filtered[index]];
  int focus = index == s->selected;
  render_rect(x - 2, y - 2, w + 4, h + 4, focus ? COL_PURPLE : COL_PANEL);
  poster(a, x, y, w, h - 18);
  render_rect(x, y + h - 18, w, 18, focus ? RGB(60, 45, 94) : COL_PANEL);
  render_text(x + 4, y + h - 18, a->original_title[0] ? a->original_title : a->title, COL_TEXT,
              w - 8);
  if (storage_favorite(a->id))
    render_rect(x + w - 10, y + 3, 7, 7, COL_PURPLE);
}
static void home(struct ScreenState *s) {
  if (!anime_count) {
    render_text(20, 85, "카탈로그를 불러올 수 없습니다.", COL_TEXT, 440);
    return;
  }
  struct Anime *a = &anime[0];
  render_rect(12, 38, 456, 67, RGB(38, 30, 66));
  poster(a, 402, 41, 56, 60);
  render_text(24, 41, "오늘의 추천 / TEST CATALOG", COL_PURPLE, 366);
  render_text(24, 62, a->original_title[0] ? a->original_title : a->title, COL_TEXT, 366);
  render_text(24, 82, a->title, COL_MUTED, 366);
  char count[80];
  snprintf(count, sizeof count, "인기 작품  |  최신 업데이트  %d / %d", s->selected + 1,
           s->filtered_count);
  render_text(12, 111, count, COL_TEXT, 456);
  int first = (s->selected / 5) * 5;
  for (int i = 0; i < 5; i++)
    card(s, first + i, 14 + i * 93, 135, 80, 84);
}
static void listing(struct ScreenState *s) {
  char title[128];
  snprintf(title, sizeof title, "%s  /  %s  /  %d 작품", tabs[s->tab], genres[s->genre_index],
           s->filtered_count);
  render_text(12, 39, title, COL_TEXT, 456);
  if (s->tab == 2)
    render_text(12, 60, s->query[0] ? s->query : "START: 검색어 입력", COL_PURPLE, 456);
  else
    render_text(12, 60,
                s->tab == 3 ? "네트워크 없이 저장된 보관함 조회"
                            : "L/R 메뉴  SELECT 장르  세모 상세",
                COL_MUTED, 456);
  int first = (s->selected / 5) * 5;
  for (int i = 0; i < 5; i++)
    card(s, first + i, 14 + i * 93, 88, 80, 130);
  if (!s->filtered_count)
    render_text(20, 133, "표시할 작품이 없습니다.", COL_MUTED, 440);
}
static void detail(struct ScreenState *s) {
  if (s->detail < 0 || s->detail >= anime_count)
    return;
  struct Anime *a = &anime[s->detail];
  poster(a, 12, 42, 96, 128);
  render_text(121, 39, a->original_title, COL_TEXT, 347);
  render_text(121, 58, a->title, COL_PURPLE, 347);
  char meta[160];
  snprintf(meta, sizeof meta, "%d  %s  %s", a->year, a->type, a->genre);
  render_text(121, 80, meta, COL_MUTED, 347);
  render_text(121, 99, a->studio, COL_MUTED, 347);
  render_text(121, 118, a->synopsis, COL_TEXT, 347);
  render_text(121, 137, "자체 테스트 작품 / 모든 회차는 테스트 영상", COL_MUTED, 347);
  char seas[96];
  snprintf(seas, sizeof seas, "시즌 %d / 에피소드 %d", a->season_count ? a->season_count : 1,
           s->episode_count);
  render_text(121, 157, seas, COL_MUTED, 347);
  const char *actions[] = {"감상", "이어보기", "보관함", "회차"};
  for (int i = 0; i < 4; i++) {
    render_rect(12 + i * 117, 179, 110, 23, i == s->action ? COL_PURPLE : COL_PANEL);
    render_text(18 + i * 117, 182, actions[i], i == s->action ? COL_BG : COL_TEXT, 99);
  }
  if (s->episode_count > 0) {
    int e = s->episode_selected;
    if (e >= s->episode_count)
      e = 0;
    char ep[128];
    snprintf(ep, sizeof ep, "EP %d  %s", s->episodes[e].number, s->episodes[e].title);
    render_text(12, 205, ep, COL_PURPLE, 456);
  } else
    render_text(12, 205, "회차 조회: 네모 / 로컬 테스트 재생 가능", COL_MUTED, 456);
}
static void keyboard(struct ScreenState *s) {
  char title[160];
  snprintf(title, sizeof title, "검색 / %s",
           s->keyboard.mode ? (s->keyboard.stage == 0   ? "한글 초성"
                               : s->keyboard.stage == 1 ? "한글 중성"
                                                        : "한글 종성 (- 없음)")
                            : "영문 · 숫자");
  render_text(12, 38, title, COL_TEXT, 456);
  render_rect(12, 62, 456, 26, COL_PANEL);
  render_text(20, 67, s->query[0] ? s->query : "검색어를 입력하세요",
              s->query[0] ? COL_TEXT : COL_MUTED, 440);
  int n = keyboard_count(&s->keyboard);
  for (int i = 0; i < n; i++) {
    int x = 15 + (i % 10) * 46, y = 99 + (i / 10) * 28;
    render_rect(x, y, 39, 23, i == s->keyboard.index ? COL_PURPLE : COL_PANEL);
    render_text(x + 12, y + 3, keyboard_key(&s->keyboard, i),
                i == s->keyboard.index ? COL_BG : COL_TEXT, 25);
  }
  render_text(12, 215, "동그라미 입력  X 삭제  네모 한/영  START 검색", COL_MUTED, 456);
}
static void options(struct ScreenState *s) {
  render_text(12, 40, "검색 옵션 / 방향키 변경", COL_TEXT, 456);
  char rows[3][96];
  snprintf(rows[0], 96, "장르: %s", genres[s->genre_index]);
  snprintf(rows[1], 96, "제작 연도: %s", s->year_filter ? "지정" : "전체");
  if (s->year_filter)
    snprintf(rows[1], 96, "제작 연도: %d", s->year_filter);
  snprintf(rows[2], 96, "유형: %s", types[s->type_index]);
  for (int i = 0; i < 3; i++) {
    render_rect(12, 75 + i * 39, 456, 31, s->option == i ? RGB(56, 43, 85) : COL_PANEL);
    render_text(23, 82 + i * 39, rows[i], s->option == i ? COL_PURPLE : COL_TEXT, 435);
  }
  render_text(12, 202, "동그라미 적용  X 뒤로  네모 초기화", COL_MUTED, 456);
}
static void login(struct ScreenState *s) {
  render_text(12, 38, "스마트폰 QR 로그인", COL_TEXT, 456);
  if (s->qr_url[0]) {
    static char last[512];
    static uint8_t qr[qrcodegen_BUFFER_LEN_MAX], temp[qrcodegen_BUFFER_LEN_MAX];
    static int valid;
    if (strcmp(last, s->qr_url)) {
      valid = qrcodegen_encodeText(s->qr_url, temp, qr, qrcodegen_Ecc_LOW, 1, 12,
                                   qrcodegen_Mask_AUTO, true);
      snprintf(last, sizeof last, "%s", s->qr_url);
    }
    if (valid) {
      int size = qrcodegen_getSize(qr);
      int scale = 170 / (size + 8);
      int left = 18, top = 64;
      render_rect(left, top, (size + 8) * scale, (size + 8) * scale, RGB(255, 255, 255));
      for (int j = 0; j < size; j++)
        for (int i = 0; i < size; i++)
          if (qrcodegen_getModule(qr, i, j))
            render_rect(left + (i + 4) * scale, top + (j + 4) * scale, scale, scale, RGB(0, 0, 0));
    }
    render_text(205, 66, "휴대폰으로 스캔한 뒤", COL_TEXT, 263);
    render_text(205, 87, "자체 계정 로그인 및 승인", COL_TEXT, 263);
    render_text(205, 114, s->qr_code, COL_PURPLE, 263);
    unsigned long long now = sceKernelGetSystemTimeWide();
    char ttl[64];
    snprintf(ttl, sizeof ttl, "남은 시간: %d초",
             s->qr_until > now ? (int)((s->qr_until - now) / 1000000) : 0);
    render_text(205, 137, ttl, COL_MUTED, 263);
    render_text(205, 164, "X 취소 / 만료 후 동그라미 재발급", COL_MUTED, 263);
    render_text(205, 190, "라프텔 공식 계정과 무관합니다", COL_MUTED, 263);
  } else {
    render_text(20, 92, "동그라미: 일회용 QR 발급", COL_PURPLE, 440);
    render_text(20, 122, "설정에서 서버와 Wi-Fi 프로필을 확인하세요.", COL_MUTED, 440);
    render_text(20, 153, "HTTPS 인증서를 검증하며 HTTP로 대체하지 않습니다.", COL_MUTED, 440);
  }
}
static void settings_screen(struct ScreenState *s) {
  render_text(12, 37, "설정 / 방향키 변경 · 동그라미 실행", COL_TEXT, 456);
  char rows[10][192];
  snprintf(rows[0], 192, "Wi-Fi 프로필: %d", settings.wifi_profile);
  snprintf(rows[1], 192, "아날로그 데드존: %d", settings.analog_deadzone);
  snprintf(rows[2], 192, "반복 시작: %d ms", settings.repeat_delay);
  snprintf(rows[3], 192, "반복 간격: %d ms", settings.repeat_rate);
  snprintf(rows[4], 192, "Wi-Fi 연결: %s · 프로필 %d",
           s->wifi_connected ? "연결됨" : "연결 필요", settings.wifi_profile);
  snprintf(rows[5], 192, "서버 카탈로그 새로고침");
  snprintf(rows[6], 192, "QR 로그인 / 계정 전환");
  snprintf(rows[7], 192, "보관함 · 기록 서버 동기화");
  snprintf(rows[8], 192, "로그아웃 및 서버 세션 폐기");
  snprintf(rows[9], 192, "로컬 테스트 영상 재생");
  int first = s->setting >= 5 ? 5 : 0;
  for (int i = first; i < first + 5 && i < 10; i++) {
    int y = 67 + (i - first) * 28;
    render_rect(12, y, 456, 25, s->setting == i ? RGB(54, 42, 82) : COL_PANEL);
    render_text(22, y + 4, rows[i], s->setting == i ? COL_PURPLE : COL_TEXT, 435);
  }
  render_text(12, 208, settings.base_url, COL_MUTED, 456);
}
static void information(struct ScreenState *s) {
  struct Anime *a = &anime[s->detail];
  render_text(12, 38, a->original_title, COL_TEXT, 456);
  render_text(12, 60, a->title, COL_PURPLE, 456);
  const char *p = a->synopsis;
  int y = 90;
  while (*p && y < 218) {
    char line[58];
    int n = 0;
    while (*p && n < 56)
      line[n++] = *p++;
    line[n] = 0;
    render_text(12, y, line, COL_TEXT, 456);
    y += 21;
  }
  render_text(12, 221, "X 또는 세모: 상세 화면으로", COL_MUTED, 456);
}
void screen_draw(struct ScreenState *s) {
  render_begin(COL_BG);
  header(s);
  if (s->view == VIEW_INFO)
    information(s);
  else if (s->view == VIEW_DETAIL)
    detail(s);
  else if (s->view == VIEW_KEYBOARD)
    keyboard(s);
  else if (s->view == VIEW_OPTIONS)
    options(s);
  else if (s->view == VIEW_LOGIN)
    login(s);
  else if (s->tab == 5)
    settings_screen(s);
  else if (s->tab == 0)
    home(s);
  else
    listing(s);
  footer(s);
  render_end();
}
