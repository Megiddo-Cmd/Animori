#include "screens.h"
#include "app.h"
#include "render.h"
#include <stdio.h>
#include <string.h>

static void header(const struct ScreenState *s) {
  render_rect(0, 0, 480, 27, RGB(16, 22, 40));
  render_rect(12, 6, 14, 14, COL_PURPLE);
  render_text(34, 4, "ANIMORI BROWSER", COL_TEXT, 220);
  render_text(356, 4, s->busy ? "LOADING" : "READY", s->busy ? COL_PURPLE : COL_MUTED, 112);
}

static void footer(const struct ScreenState *s) {
  render_rect(0, 245, 480, 27, RGB(18, 25, 44));
  if (s->view == VIEW_PAGE)
    render_text(10, 249, "↑↓ 항목  ←→ 이동  ○ 선택  △ 주소  START 새로고침  SELECT 설정", COL_TEXT, 462);
  else if (s->view == VIEW_SETTINGS)
    render_text(10, 249, "↑↓ 선택  ○ 편집  ←→ Wi-Fi 프로필  X 뒤로", COL_TEXT, 462);
  else if (s->view == VIEW_KEYBOARD)
    render_text(10, 249, "○ 문자  X 삭제  □ 레이아웃  △ 완료", COL_TEXT, 462);
  else
    render_text(10, 249, "○ 계속  X 취소", COL_TEXT, 462);
}

static void page_view(const struct ScreenState *s) {
  char row[160];
  render_rect(8, 30, 464, 22, COL_PANEL);
  render_text(14, 32, s->url[0] ? s->url : "주소 입력: △", COL_TEXT, 450);
  render_text(12, 55, s->document.title[0] ? s->document.title : "페이지", COL_PURPLE, 456);
  int rows = 7;
  int first = s->scroll;
  for (int i = 0; i < rows; i++) {
    int line = first + i;
    if (line >= 0 && line < s->document.line_count)
      render_text(12, 76 + i * 19, s->document.lines[line], COL_TEXT, 456);
  }
  if (s->document.line_count == 0 && !s->busy)
    render_text(12, 83, "페이지가 비어 있습니다. △ 주소를 입력해 이동하세요.", COL_MUTED, 456);
  if (s->document.item_count > 0) {
    int sel = s->selected_item;
    if (sel < 0 || sel >= s->document.item_count)
      sel = 0;
    const struct BrowserItem *item = &s->document.items[sel];
    render_rect(8, 211, 464, 20, RGB(31, 37, 59));
    snprintf(row, sizeof row, "> %d/%d %s", sel + 1, s->document.item_count,
             item->label[0] ? item->label : "항목");
    render_text(12, 212, row, COL_PURPLE, 452);
    if (item->kind == BROWSER_ITEM_TEXT || item->kind == BROWSER_ITEM_PASSWORD ||
        item->kind == BROWSER_ITEM_CHECKBOX) {
      char value[96];
      if (item->kind == BROWSER_ITEM_PASSWORD && !s->show_password) {
        size_t n = strlen(item->value);
        if (n > sizeof value - 1)
          n = sizeof value - 1;
        memset(value, '*', n);
        value[n] = 0;
      } else
        snprintf(value, sizeof value, "%s", item->value);
      snprintf(row, sizeof row, "%s: %s%s", item->name[0] ? item->name : "값", value,
               item->kind == BROWSER_ITEM_PASSWORD ? (s->show_password ? "  [표시]" : "  [□ 표시]") : "");
      render_text(12, 231, row, item->kind == BROWSER_ITEM_PASSWORD ? COL_MUTED : COL_TEXT, 456);
    } else {
      render_text(12, 231, s->message, COL_MUTED, 456);
    }
  } else {
    render_text(12, 214, s->message, COL_MUTED, 456);
  }
  if (s->http_status)
    render_text(404, 55, "HTTP", COL_MUTED, 60);
}

static void settings_view(const struct ScreenState *s) {
  char row[200];
  render_text(12, 36, "설정", COL_TEXT, 456);
  render_rect(10, 61, 460, 28, s->selected_item == 0 ? RGB(54, 42, 82) : COL_PANEL);
  snprintf(row, sizeof row, "브릿지 프록시: %s", settings.base_url[0] ? settings.base_url : "미설정");
  render_text(18, 66, row, s->selected_item == 0 ? COL_PURPLE : COL_TEXT, 445);
  render_rect(10, 96, 460, 28, s->selected_item == 1 ? RGB(54, 42, 82) : COL_PANEL);
  snprintf(row, sizeof row, "기존 PSP Wi-Fi 프로필: %d", settings.wifi_profile);
  render_text(18, 101, row, s->selected_item == 1 ? COL_PURPLE : COL_TEXT, 445);
  render_text(12, 143, "프록시 주소 예: http://192.168.1.20:8888", COL_MUTED, 456);
  render_text(12, 164, "PSP → 브릿지 구간은 HTTP 평문입니다.", COL_PURPLE, 456);
  render_text(12, 185, "브릿지는 POST 본문(비밀번호 포함)을 로그에 기록합니다.", COL_PURPLE, 456);
  render_text(12, 206, "로그인·실계정 비밀번호 전송은 권장하지 않습니다.", COL_MUTED, 456);
}

static void keyboard_view(const struct ScreenState *s) {
  const char *layout = s->keyboard.mode == 0 ? "abc" : s->keyboard.mode == 1 ? "ABC" : "SYM";
  char value[160];
  if (s->input_target == 2 && s->selected_item >= 0 &&
      s->selected_item < s->document.item_count &&
      s->document.items[s->selected_item].kind == BROWSER_ITEM_PASSWORD && !s->show_password) {
    size_t n = strlen(s->input);
    if (n >= sizeof value)
      n = sizeof value - 1;
    memset(value, '*', n);
    value[n] = 0;
  } else
    snprintf(value, sizeof value, "%s", s->input);
  render_text(12, 34, "입력", COL_PURPLE, 400);
  render_text(412, 34, layout, COL_MUTED, 56);
  render_rect(10, 56, 460, 22, COL_PANEL);
  render_text(15, 58, value, COL_TEXT, 450);
  int count = keyboard_count(&s->keyboard);
  for (int i = 0; i < count; i++) {
    int x = 12 + (i % 9) * 51;
    int y = 84 + (i / 9) * 25;
    render_rect(x, y, 45, 21, i == s->keyboard.index ? COL_PURPLE : COL_PANEL);
    render_text(x + 17, y + 2, keyboard_key(&s->keyboard, i),
                i == s->keyboard.index ? COL_BG : COL_TEXT, 30);
  }
  if (s->input_target == 2 && s->selected_item >= 0 &&
      s->selected_item < s->document.item_count &&
      s->document.items[s->selected_item].kind == BROWSER_ITEM_PASSWORD)
    render_text(12, 235, "□ 표시 전환  SELECT 키보드 레이아웃", COL_MUTED, 456);
}

static void warning_view(void) {
  render_text(12, 43, "비밀번호 제출 경고", COL_PURPLE, 456);
  render_text(12, 78, "이 브릿지는 POST 본문을 로그에 평문으로 남깁니다.", COL_TEXT, 456);
  render_text(12, 101, "PSP와 브릿지 사이도 암호화되지 않습니다.", COL_TEXT, 456);
  render_text(12, 134, "실계정 비밀번호를 계속 보내시겠습니까?", COL_PURPLE, 456);
  render_text(12, 176, "○ 계속 제출   X 취소", COL_MUTED, 456);
}

void screen_draw(struct ScreenState *s) {
  render_begin(COL_BG);
  header(s);
  if (s->view == VIEW_SETTINGS)
    settings_view(s);
  else if (s->view == VIEW_KEYBOARD)
    keyboard_view(s);
  else if (s->view == VIEW_PASSWORD_WARNING)
    warning_view();
  else
    page_view(s);
  footer(s);
  render_end();
}
