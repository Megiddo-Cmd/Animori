#include "app.h"
#include "browser.h"
#include "input.h"
#include "keyboard.h"
#include "net.h"
#include "render.h"
#include "screens.h"
#include <pspctrl.h>
#include <pspkernel.h>
#include <psppower.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

PSP_MODULE_INFO("Animori Browser", 0, 0, 1);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(256);
PSP_HEAP_SIZE_KB(-4096);

#define RESPONSE_CAP 32768
#define FORM_BODY_CAP 8192
#define URL_CAP 512

static volatile int running = 1;
static struct ScreenState screen;
static struct {
  volatile int state; /* 0 idle, 1 queued, 2 running, 3 complete */
  char proxy[256];
  char url[URL_CAP];
  char method[8];
  char body[FORM_BODY_CAP];
  char response[RESPONSE_CAP];
  char error[160];
  int status;
} job;
static int worker_started;

static int exit_callback(int a, int b, void *p) {
  (void)a;
  (void)b;
  (void)p;
  running = 0;
  net_cancel();
  return 0;
}

static int callback_thread(SceSize argc, void *argv) {
  (void)argc;
  (void)argv;
  int cb = sceKernelCreateCallback("Animori Browser Exit", exit_callback, NULL);
  if (cb >= 0)
    sceKernelRegisterExitCallback(cb);
  sceKernelSleepThreadCB();
  return 0;
}

static int network_worker(SceSize argc, void *argv) {
  (void)argc;
  (void)argv;
  while (running) {
    if (job.state == 1) {
      job.state = 2;
      job.error[0] = 0;
      if (net_init() < 0) {
        job.status = NET_ERR_INIT;
        snprintf(job.error, sizeof(job.error), "%s", net_error());
      } else if (!net_connected() && net_connect(settings.wifi_profile) < 0) {
        job.status = NET_ERR_CONNECTION;
        snprintf(job.error, sizeof(job.error), "%s", net_error());
      } else {
        job.status = net_browser_request(job.proxy, job.url, job.method,
                                         job.body[0] ? job.body : NULL,
                                         job.response, sizeof(job.response));
        snprintf(job.error, sizeof(job.error), "%s", net_error());
      }
      job.state = 3;
    }
    sceKernelDelayThread(10000);
  }
  net_shutdown();
  return 0;
}

static void message(const char *text) {
  snprintf(screen.message, sizeof(screen.message), "%s", text ? text : "");
}

static int queue_request(const char *url, const char *method, const char *body) {
  if (!worker_started) {
    message("네트워크 작업 스레드가 준비되지 않았습니다.");
    return -1;
  }
  if (job.state != 0) {
    message("이전 네트워크 요청이 끝날 때까지 기다리세요.");
    return -1;
  }
  if (!settings.base_url[0]) {
    message("SELECT 설정에서 Python 브릿지 주소를 먼저 입력하세요.");
    screen.view = VIEW_SETTINGS;
    return -1;
  }
  if (!url || strlen(url) >= sizeof(job.url) || strlen(settings.base_url) >= sizeof(job.proxy)) {
    message("주소가 너무 깁니다.");
    return -1;
  }
  snprintf(job.proxy, sizeof(job.proxy), "%s", settings.base_url);
  snprintf(job.url, sizeof(job.url), "%s", url);
  snprintf(job.method, sizeof(job.method), "%s", method);
  snprintf(job.body, sizeof(job.body), "%s", body ? body : "");
  job.response[0] = 0;
  job.error[0] = 0;
  job.status = 0;
  screen.http_status = 0;
  screen.busy = 1;
  net_clear_cancel();
  job.state = 1;
  return 0;
}

static int canonical_url(const char *input, char *out, size_t cap) {
  char absolute[URL_CAP];
  const char *base = screen.url[0] ? screen.url : "http://example.com/";
  size_t n;
  if (!input || !input[0])
    return 0;
  while (*input == ' ' || *input == '\t')
    input++;
  n = strlen(input);
  while (n && (input[n - 1] == ' ' || input[n - 1] == '\t'))
    n--;
  if (!n || n >= sizeof(absolute))
    return 0;
  memcpy(absolute, input, n);
  absolute[n] = 0;
  char *hash = strchr(absolute, '#');
  if (hash)
    *hash = 0;
  if (!strstr(absolute, "://")) {
    char with_scheme[URL_CAP];
    if (snprintf(with_scheme, sizeof(with_scheme), "http://%s", absolute) >= (int)sizeof(with_scheme))
      return 0;
    snprintf(absolute, sizeof(absolute), "%s", with_scheme);
  }
  return browser_resolve_url(base, absolute, out, cap);
}

static void navigate(const char *url, const char *method, const char *body) {
  if (!url || !url[0]) {
    message("△ 키로 웹 주소를 입력하세요.");
    return;
  }
  snprintf(screen.url, sizeof(screen.url), "%s", url);
  browser_document_reset(&screen.document);
  screen.selected_item = 0;
  screen.scroll = 0;
  screen.show_password = 0;
  message("브릿지로 요청 중…");
  queue_request(screen.url, method ? method : "GET", body);
}

static void completed_request(void) {
  if (job.state != 3)
    return;
  job.state = 0;
  screen.busy = 0;
  screen.http_status = job.status > 0 ? job.status : 0;
  if (job.status >= 200 && job.status < 300) {
    browser_parse_html(job.response, screen.url, &screen.document);
    if (screen.document.item_count > 0)
      screen.selected_item = 0;
    message(job.status == 200 ? "완료 · 링크 또는 폼 항목을 선택하세요." : "요청 완료");
  } else if (job.status >= 300) {
    browser_parse_html(job.response, screen.url, &screen.document);
    char text[160];
    snprintf(text, sizeof(text), "HTTP %d · 리다이렉트/오류는 브릿지 호환성에 따라 제한됩니다.", job.status);
    message(text);
  } else {
    message(job.error[0] ? job.error : "네트워크 요청에 실패했습니다.");
  }
}

static void begin_input(int target) {
  screen.input_target = target;
  screen.keyboard.mode = 0;
  screen.keyboard.index = 0;
  screen.keyboard.stage = 0;
  if (target == 0)
    snprintf(screen.input, sizeof(screen.input), "%s", screen.url);
  else if (target == 1)
    snprintf(screen.input, sizeof(screen.input), "%s", settings.base_url);
  else if (target == 2 && screen.selected_item >= 0 &&
           screen.selected_item < screen.document.item_count)
    snprintf(screen.input, sizeof(screen.input), "%s",
             screen.document.items[screen.selected_item].value);
  else
    screen.input[0] = 0;
  screen.show_password = 0;
  screen.view = VIEW_KEYBOARD;
}

static void finish_input(void) {
  if (screen.input_target == 0) {
    char target[URL_CAP];
    if (!canonical_url(screen.input, target, sizeof(target))) {
      message("HTTP 또는 HTTPS 주소를 확인하세요.");
      screen.view = VIEW_PAGE;
      return;
    }
    screen.view = VIEW_PAGE;
    navigate(target, "GET", NULL);
  } else if (screen.input_target == 1) {
    char proxy[256];
    const char *value = screen.input;
    if (value[0] && strncmp(value, "http://", 7) != 0 &&
        strncmp(value, "https://", 8) != 0) {
      if (snprintf(proxy, sizeof(proxy), "http://%s", value) >= (int)sizeof(proxy)) {
        message("프록시 주소가 너무 깁니다.");
        screen.view = VIEW_SETTINGS;
        return;
      }
      value = proxy;
    }
    if (strncmp(value, "http://", 7) != 0 || strlen(value) >= sizeof(settings.base_url)) {
      message("프록시 형식은 http://호스트:포트 입니다.");
      screen.view = VIEW_SETTINGS;
      return;
    }
    snprintf(settings.base_url, sizeof(settings.base_url), "%s", value);
    while (strlen(settings.base_url) > 7 && settings.base_url[strlen(settings.base_url) - 1] == '/')
      settings.base_url[strlen(settings.base_url) - 1] = 0;
    storage_save_settings();
    message("브릿지 프록시 주소를 저장했습니다.");
    screen.view = VIEW_SETTINGS;
  } else if (screen.input_target == 2 && screen.selected_item >= 0 &&
             screen.selected_item < screen.document.item_count) {
    struct BrowserItem *item = &screen.document.items[screen.selected_item];
    snprintf(item->value, sizeof(item->value), "%s", screen.input);
    screen.view = VIEW_PAGE;
    message("폼 입력을 로컬 페이지 상태에 저장했습니다.");
  }
}

static void open_form(int form_index, int warning_confirmed);

static void activate_item(void) {
  if (screen.selected_item < 0 || screen.selected_item >= screen.document.item_count)
    return;
  struct BrowserItem *item = &screen.document.items[screen.selected_item];
  if (item->kind == BROWSER_ITEM_LINK) {
    navigate(item->url, "GET", NULL);
  } else if (item->kind == BROWSER_ITEM_TEXT || item->kind == BROWSER_ITEM_PASSWORD) {
    begin_input(2);
  } else if (item->kind == BROWSER_ITEM_CHECKBOX) {
    item->checked = !item->checked;
    message(item->checked ? "체크됨" : "체크 해제됨");
  } else if (item->kind == BROWSER_ITEM_SUBMIT) {
    if (item->form_index >= 0) {
      for (int i = 0; i < screen.document.item_count; i++)
        if (screen.document.items[i].kind == BROWSER_ITEM_SUBMIT &&
            screen.document.items[i].form_index == item->form_index)
          screen.document.items[i].checked = 0;
      item->checked = 1;
      open_form(item->form_index, 0);
    }
  }
}

static void open_form(int form_index, int warning_confirmed) {
  char body[FORM_BODY_CAP];
  char target[URL_CAP];
  int has_password = 0;
  if (form_index < 0 || form_index >= screen.document.form_count) {
    message("폼 정의를 찾을 수 없습니다.");
    return;
  }
  if (!browser_build_form_body(&screen.document, form_index, body, sizeof(body), &has_password)) {
    message("폼 데이터가 너무 큽니다.");
    return;
  }
  if (has_password && !warning_confirmed) {
    screen.pending_form = form_index;
    screen.view = VIEW_PASSWORD_WARNING;
    return;
  }
  const struct BrowserForm *form = &screen.document.forms[form_index];
  if (!form->action[0]) {
    message("폼 주소를 확인할 수 없습니다.");
    return;
  }
  if (form->method_post) {
    navigate(form->action, "POST", body);
  } else {
    int n = snprintf(target, sizeof(target), "%s%s%s", form->action,
                     body[0] ? (strchr(form->action, '?') ? "&" : "?") : "", body);
    if (n < 0 || n >= (int)sizeof(target)) {
      message("GET 폼의 주소가 너무 깁니다.");
      return;
    }
    navigate(target, "GET", NULL);
  }
}

static void handle_keyboard(unsigned buttons) {
  int count = keyboard_count(&screen.keyboard);
  if (count <= 0)
    return;
  if (buttons & PSP_CTRL_LEFT)
    screen.keyboard.index = (screen.keyboard.index + count - 1) % count;
  if (buttons & PSP_CTRL_RIGHT)
    screen.keyboard.index = (screen.keyboard.index + 1) % count;
  if (buttons & PSP_CTRL_UP)
    screen.keyboard.index = (screen.keyboard.index + count - 9) % count;
  if (buttons & PSP_CTRL_DOWN)
    screen.keyboard.index = (screen.keyboard.index + 9) % count;
  if (buttons & PSP_CTRL_CIRCLE)
    keyboard_accept(&screen.keyboard, screen.input, sizeof(screen.input));
  if (buttons & PSP_CTRL_CROSS) {
    if (screen.input[0])
      keyboard_delete(screen.input);
    else
      screen.view = screen.input_target == 1 ? VIEW_SETTINGS : VIEW_PAGE;
  }
  if (buttons & PSP_CTRL_SQUARE) {
    if (screen.input_target == 2 && screen.selected_item >= 0 &&
        screen.selected_item < screen.document.item_count &&
        screen.document.items[screen.selected_item].kind == BROWSER_ITEM_PASSWORD)
      screen.show_password = !screen.show_password;
    else {
      screen.keyboard.mode = (screen.keyboard.mode + 1) % 3;
      screen.keyboard.index = 0;
    }
  }
  if (buttons & PSP_CTRL_SELECT) {
    screen.keyboard.mode = (screen.keyboard.mode + 1) % 3;
    screen.keyboard.index = 0;
  }
  if (buttons & PSP_CTRL_TRIANGLE)
    finish_input();
}

static void handle(unsigned buttons) {
  if (screen.view == VIEW_KEYBOARD) {
    handle_keyboard(buttons);
    return;
  }
  if (screen.view == VIEW_PASSWORD_WARNING) {
    if (buttons & PSP_CTRL_CIRCLE) {
      int form = screen.pending_form;
      screen.view = VIEW_PAGE;
      message("확인했습니다. 브릿지로 폼을 보내는 중…");
      open_form(form, 1);
    } else if (buttons & PSP_CTRL_CROSS) {
      screen.view = VIEW_PAGE;
      message("폼 제출을 취소했습니다. 입력은 페이지 안에 남아 있습니다.");
    }
    return;
  }
  if (screen.view == VIEW_SETTINGS) {
    if (buttons & PSP_CTRL_UP)
      screen.selected_item = 0;
    if (buttons & PSP_CTRL_DOWN)
      screen.selected_item = 1;
    if (screen.selected_item == 1) {
      if (buttons & PSP_CTRL_LEFT) {
        settings.wifi_profile = settings.wifi_profile > 1 ? settings.wifi_profile - 1 : 10;
        storage_save_settings();
      }
      if (buttons & PSP_CTRL_RIGHT) {
        settings.wifi_profile = settings.wifi_profile < 10 ? settings.wifi_profile + 1 : 1;
        storage_save_settings();
      }
    }
    if ((buttons & PSP_CTRL_CIRCLE) && screen.selected_item == 0)
      begin_input(1);
    if (buttons & PSP_CTRL_CROSS)
      screen.view = VIEW_PAGE;
    return;
  }
  if (screen.busy) {
    if (buttons & PSP_CTRL_CROSS) {
      net_cancel();
      message("요청 취소 중…");
    }
    return;
  }
  if (buttons & PSP_CTRL_SELECT) {
    screen.view = VIEW_SETTINGS;
    screen.selected_item = 0;
    return;
  }
  if (buttons & PSP_CTRL_TRIANGLE) {
    begin_input(0);
    return;
  }
  if (buttons & PSP_CTRL_START) {
    if (screen.url[0])
      navigate(screen.url, "GET", NULL);
    else
      message("△ 주소를 입력하고 ○ 키로 문자를 추가하세요.");
    return;
  }
  if (buttons & PSP_CTRL_LTRIGGER) {
    if (screen.scroll > 0)
      screen.scroll--;
  }
  if (buttons & PSP_CTRL_RTRIGGER) {
    if (screen.scroll + 7 < screen.document.line_count)
      screen.scroll++;
  }
  if (screen.document.item_count > 0) {
    if (buttons & PSP_CTRL_UP)
      screen.selected_item = (screen.selected_item + screen.document.item_count - 1) % screen.document.item_count;
    if (buttons & PSP_CTRL_DOWN)
      screen.selected_item = (screen.selected_item + 1) % screen.document.item_count;
    if (buttons & PSP_CTRL_LEFT)
      screen.selected_item = (screen.selected_item + screen.document.item_count - 1) % screen.document.item_count;
    if (buttons & PSP_CTRL_RIGHT)
      screen.selected_item = (screen.selected_item + 1) % screen.document.item_count;
    if ((buttons & PSP_CTRL_SQUARE) &&
        screen.document.items[screen.selected_item].kind == BROWSER_ITEM_PASSWORD) {
      screen.show_password = !screen.show_password;
      message(screen.show_password ? "비밀번호 입력값 표시" : "비밀번호 입력값 마스킹");
    }
    if (buttons & PSP_CTRL_CIRCLE)
      activate_item();
  }
}

int main(void) {
  SceUID callback_tid, worker_tid;
  storage_init();
  memset(&screen, 0, sizeof(screen));
  browser_document_reset(&screen.document);
  screen.view = VIEW_PAGE;
  screen.pending_form = -1;
  screen.keyboard.mode = 0;
  screen.selected_item = 0;
  message("SELECT 설정에서 브릿지 주소를 입력한 뒤 △ 로 이동하세요.");
  sceCtrlSetSamplingCycle(0);
  sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
  render_init();

  callback_tid = sceKernelCreateThread("Animori browser callbacks", callback_thread, 0x11,
                                       0x1000, THREAD_ATTR_USER, NULL);
  if (callback_tid >= 0)
    sceKernelStartThread(callback_tid, 0, NULL);
  worker_tid = sceKernelCreateThread("Animori proxy worker", network_worker, 0x18,
                                     0x8000, THREAD_ATTR_USER, NULL);
  if (worker_tid >= 0 && sceKernelStartThread(worker_tid, 0, NULL) >= 0)
    worker_started = 1;
  else
    message("네트워크 작업 스레드를 시작하지 못했습니다.");

  while (running) {
    completed_request();
    unsigned buttons = input_poll();
    if (buttons)
      handle(buttons);
    screen_draw(&screen);
    sceKernelDelayThread(16000);
  }
  running = 0;
  net_cancel();
  if (worker_started)
    sceKernelWaitThreadEnd(worker_tid, NULL);
  render_shutdown();
  sceKernelExitGame();
  return 0;
}
