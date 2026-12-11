#include "app.h"
#include "input.h"
#include "keyboard.h"
#include "net.h"
#include "player.h"
#include "render.h"
#include "screens.h"
#include <cjson/cJSON.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspiofilemgr.h>
#include <pspkernel.h>
#include <psppower.h>
#include <psputility.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
PSP_MODULE_INFO("Animori", 0, 0, 1);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(256);
PSP_HEAP_SIZE_KB(-4096);
static volatile int running = 1;
static volatile int net_ready;
static struct ScreenState screen;
static pspUtilityNetconfData netconf_dialog;
static int netconf_active;
static const char *genres[] = {"",        "Adventure", "Drama",  "Comedy", "Mystery",
                               "Fantasy", "Music",     "Sci-Fi", "Romance"};
static const char *types[] = {"", "TV", "Movie", "OVA"};
enum {
  J_CATALOG = 1,
  J_QR,
  J_POLL,
  J_CANCEL,
  J_EPISODES,
  J_SEARCH,
  J_ME,
  J_FAVORITES,
  J_HISTORY,
  J_FAV_WRITE,
  J_HIST_WRITE,
  J_LOGOUT,
  J_DOWNLOAD
};
static struct {
  volatile int state;
  int kind, index, desired, status;
  char base[256], path[768], method[8], body[2048], auth[128], response[API_CAP];
} job;
static char qr_id[64], poll_token[128];
static unsigned long long next_poll, next_sync;
static int sync_stage;
static int safe_id(const char *id) {
  if (!id || !*id)
    return 0;
  for (; *id; id++)
    if (!((*id >= 'a' && *id <= 'z') || (*id >= 'A' && *id <= 'Z') || (*id >= '0' && *id <= '9') ||
          *id == '-'))
      return 0;
  return 1;
}
static int exit_callback(int a, int b, void *p) {
  (void)a;
  (void)b;
  (void)p;
  running = 0;
  net_cancel();
  return 0;
}
static int callbacks(SceSize a, void *p) {
  (void)a;
  (void)p;
  int cb = sceKernelCreateCallback("Animori Exit", exit_callback, NULL);
  sceKernelRegisterExitCallback(cb);
  sceKernelSleepThreadCB();
  return 0;
}
static int worker(SceSize a, void *p) {
  (void)a;
  (void)p;
  net_init();
  net_ready = 1;
  while (running) {
    if (job.state == 1) {
      job.state = 2;
      if (job.kind == J_DOWNLOAD)
        job.status =
            net_download(job.base, job.path, "cache/network-test.amv", 16 * 1024 * 1024) == 0 ? 200
                                                                                              : -1;
      else
        job.status = net_request(job.base, job.method, job.path, job.body[0] ? job.body : NULL,
                                 job.auth, job.response, sizeof job.response);
      job.state = 3;
    }
    sceKernelDelayThread(10000);
  }
  net_shutdown();
  return 0;
}
static void message(const char *s) {
  snprintf(screen.message, sizeof screen.message, "%s", s ? s : "");
}
static void open_netconf(void) {
  int rc;
  if (job.state || netconf_active) {
    message("네트워크 작업이 끝난 뒤 PSP 네트워크 설정을 여세요.");
    return;
  }
  if (!net_ready) {
    message("네트워크 초기화 중입니다. 잠시 후 다시 시도하세요.");
    return;
  }
  memset(&netconf_dialog, 0, sizeof netconf_dialog);
  netconf_dialog.base.size = sizeof netconf_dialog;
  netconf_dialog.base.language = PSP_SYSTEMPARAM_LANGUAGE_ENGLISH;
  sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &netconf_dialog.base.language);
  netconf_dialog.base.buttonSwap = PSP_UTILITY_ACCEPT_CIRCLE;
  sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_BUTTON_SWAP,
                              &netconf_dialog.base.buttonSwap);
  netconf_dialog.base.graphicsThread = 17;
  netconf_dialog.base.accessThread = 19;
  netconf_dialog.base.fontThread = 18;
  netconf_dialog.base.soundThread = 16;
  netconf_dialog.action = PSP_NETCONF_ACTION_CONNECTAP;
  rc = sceUtilityNetconfInitStart(&netconf_dialog);
  if (rc < 0) {
    char error[80];
    snprintf(error, sizeof error, "PSP 네트워크 창 실행 실패 0x%08X", (unsigned)rc);
    message(error);
    return;
  }
  netconf_active = 1;
}
static void update_netconf(void) {
  int status = sceUtilityNetconfGetStatus();
  if (status == PSP_UTILITY_DIALOG_INIT || status == PSP_UTILITY_DIALOG_VISIBLE) {
    sceUtilityNetconfUpdate(1);
  } else if (status == PSP_UTILITY_DIALOG_QUIT) {
    int rc = sceUtilityNetconfShutdownStart();
    if (rc < 0) {
      netconf_active = 0;
      message("PSP 네트워크 창을 닫지 못했습니다.");
    }
  } else if (status == PSP_UTILITY_DIALOG_FINISHED) {
    netconf_active = 0;
    screen.wifi_connected = net_connected();
    screen.online = 0;
    if (screen.wifi_connected)
      message("PSP 네트워크 연결 완료. 카탈로그 또는 로그인을 시도하세요.");
    else
      message("Wi-Fi 연결이 확인되지 않았습니다. PSP 네트워크 설정을 다시 확인하세요.");
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    input_reset();
  } else if (status == PSP_UTILITY_DIALOG_NONE) {
    netconf_active = 0;
    message("PSP 네트워크 설정 창이 종료되었습니다.");
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    input_reset();
  } else if (status < 0) {
    char error[80];
    netconf_active = 0;
    snprintf(error, sizeof error, "PSP 네트워크 창 오류 0x%08X", (unsigned)status);
    message(error);
    input_reset();
  }
}
static int submit(int kind, const char *method, const char *path, const char *body,
                  const char *auth, int index, int desired) {
  if (job.state)
    return -1;
  job.kind = kind;
  job.index = index;
  job.desired = desired;
  snprintf(job.base, sizeof job.base, "%s", settings.base_url);
  snprintf(job.method, sizeof job.method, "%s", method);
  snprintf(job.path, sizeof job.path, "%s", path);
  snprintf(job.body, sizeof job.body, "%s", body ? body : "");
  snprintf(job.auth, sizeof job.auth, "%s", auth ? auth : "");
  job.response[0] = 0;
  net_clear_cancel();
  screen.busy = 1;
  job.state = 1;
  return 0;
}
static const char *jstr(cJSON *j, const char *k) {
  cJSON *v = cJSON_GetObjectItemCaseSensitive(j, k);
  return cJSON_IsString(v) ? v->valuestring : "";
}
static int jint(cJSON *j, const char *k) {
  cJSON *v = cJSON_GetObjectItemCaseSensitive(j, k);
  return cJSON_IsNumber(v) ? v->valueint : 0;
}
static void filter(void) {
  int n = catalog_search(screen.tab == 2 ? screen.query : "", genres[screen.genre_index],
                         screen.year_filter, types[screen.type_index], screen.filtered, MAX_ANIME);
  if (screen.tab == 3) {
    int j = 0;
    for (int i = 0; i < n; i++)
      if (storage_favorite(anime[screen.filtered[i]].id))
        screen.filtered[j++] = screen.filtered[i];
    n = j;
  }
  if (screen.tab == 4) {
    int j = 0;
    for (int h = library.history_count - 1; h >= 0; h--)
      if (library.history[h].dirty != -1) {
        for (int i = 0; i < anime_count; i++)
          if (!strcmp(library.history[h].anime_id, anime[i].id)) {
            int exists = 0;
            for (int k = 0; k < j; k++)
              if (screen.filtered[k] == i)
                exists = 1;
            if (!exists && j < MAX_ANIME)
              screen.filtered[j++] = i;
          }
      }
    n = j;
  }
  screen.filtered_count = n;
  if (screen.selected >= n)
    screen.selected = n ? n - 1 : 0;
  if (screen.selected < 0)
    screen.selected = 0;
}
static void url_encode(const char *in, char *out, int cap) {
  static const char hex[] = "0123456789ABCDEF";
  int n = 0;
  for (; *in && n < cap - 4; in++) {
    unsigned char c = *in;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
        c == '_' || c == '.') {
      out[n++] = c;
    } else {
      out[n++] = '%';
      out[n++] = hex[c >> 4];
      out[n++] = hex[c & 15];
    }
  }
  out[n] = 0;
}
static void search_server(void) {
  char q[288], g[144], t[64], path[768], year[40] = "";
  url_encode(screen.query, q, sizeof q);
  url_encode(genres[screen.genre_index], g, sizeof g);
  url_encode(types[screen.type_index], t, sizeof t);
  if (screen.year_filter)
    snprintf(year, sizeof year, "&year=%d", screen.year_filter);
  snprintf(path, sizeof path, "/api/v1/search?q=%s%s%s%s%s%s", q, *g ? "&genre=" : "", g, year,
           *t ? "&type=" : "", t);
  submit(J_SEARCH, "GET", path, NULL, NULL, 0, 0);
}
static void episodes_local(int index) {
  screen.episode_count = 0;
  screen.episode_selected = 0;
  if (index < 0 || index >= anime_count)
    return;
  char path[192];
  if (safe_id(anime[index].id)) {
    snprintf(path, sizeof path, "cache/episodes_%s.json", anime[index].id);
    FILE *f = fopen(path, "rb");
    if (!f) {
      snprintf(path, sizeof path, "assets/episodes_%s.json", anime[index].id);
      f = fopen(path, "rb");
    }
    if (f) {
      char *buf = malloc(API_CAP);
      if (buf) {
        int n = fread(buf, 1, API_CAP - 1, f);
        buf[n] = 0;
        screen.episode_count = episodes_parse(buf, screen.episodes, MAX_EPISODES);
        if (screen.episode_count < 0)
          screen.episode_count = 0;
        free(buf);
      }
      fclose(f);
    }
  }
  if (!screen.episode_count) {
    struct Anime *a = &anime[index];
    struct Episode *e = &screen.episodes[0];
    memset(e, 0, sizeof *e);
    snprintf(e->id, sizeof e->id, "%s", a->episode_id);
    snprintf(e->title, sizeof e->title, "%s", a->episode_title);
    snprintf(e->video_url, sizeof e->video_url, "%s", a->video_url);
    e->number = 1;
    e->duration = a->duration ? a->duration : 8;
    screen.episode_count = *e->id ? 1 : 0;
  }
}
static void open_detail(void) {
  if (!screen.filtered_count)
    return;
  screen.detail = screen.filtered[screen.selected];
  screen.action = 0;
  screen.view = VIEW_DETAIL;
  episodes_local(screen.detail);
  for (int h = library.history_count - 1; h >= 0; h--)
    if (!strcmp(library.history[h].anime_id, anime[screen.detail].id) &&
        library.history[h].dirty != -1) {
      for (int e = 0; e < screen.episode_count; e++)
        if (!strcmp(library.history[h].episode_id, screen.episodes[e].id))
          screen.episode_selected = e;
      break;
    }
  char path[160];
  snprintf(path, sizeof path, "/api/v1/anime/%s/episodes", anime[screen.detail].id);
  if (screen.online && job.state == 0)
    submit(J_EPISODES, "GET", path, NULL, NULL, screen.detail, 0);
}
static void play(const char *path, int resume) {
  if (job.state) {
    message("네트워크 작업 후 다시 시도하세요.");
    return;
  }
  if (screen.detail < 0 || screen.detail >= anime_count || !screen.episode_count) {
    message("재생할 테스트 에피소드가 없습니다.");
    return;
  }
  struct Episode *e = &screen.episodes[screen.episode_selected];
  int position = resume ? storage_resume(e->id) : 0, end = position;
  int result = player_run(path, position, &end);
  if (result >= 0) {
    storage_history(anime[screen.detail].id, e->id, end, 8);
    message("시청 위치를 로컬에 저장했습니다.");
  } else
    message("영상 파일·포맷을 확인하세요.");
  sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
  input_reset();
}
static void request_qr(void) {
  if (settings.session[0]) {
    message("계정 전환은 로그아웃 후 진행하세요.");
    return;
  }
  screen.view = VIEW_LOGIN;
  screen.qr_url[0] = 0;
  qr_id[0] = poll_token[0] = 0;
  submit(J_QR, "POST", "/api/v1/auth/qr", "{}", NULL, 0, 0);
}
static void begin_logout(void) {
  if (job.state) {
    message("네트워크 작업 후 로그아웃을 재시도하세요.");
    return;
  }
  if (!settings.session[0]) {
    message("로그인하지 않은 상태입니다.");
    return;
  }
  snprintf(settings.revocation_token, sizeof settings.revocation_token, "%s", settings.session);
  settings.session[0] = 0;
  storage_set_user("");
  storage_save_settings();
  submit(J_LOGOUT, "POST", "/api/v1/auth/logout", "{}", settings.revocation_token, 0, 0);
  message("로컬 로그아웃 / 서버 세션 폐기 요청 중");
  filter();
}
static void merge_favorites(cJSON *r) {
  for (int i = 0; i < library.favorite_count; i++)
    if (!library.favorites[i].dirty)
      library.favorites[i].active = 0;
  cJSON *j;
  cJSON_ArrayForEach(j, cJSON_GetObjectItem(r, "items")) {
    const char *id = jstr(j, "id");
    if (!safe_id(id))
      continue;
    int k = -1;
    for (int i = 0; i < library.favorite_count; i++)
      if (!strcmp(id, library.favorites[i].anime_id))
        k = i;
    if (k < 0 && library.favorite_count < MAX_LIBRARY) {
      k = library.favorite_count++;
      memset(&library.favorites[k], 0, sizeof library.favorites[k]);
      snprintf(library.favorites[k].anime_id, 32, "%s", id);
    }
    if (k >= 0 && !library.favorites[k].dirty)
      library.favorites[k].active = 1;
  }
  storage_save_library();
  filter();
}
static void merge_history(cJSON *r) {
  cJSON *j;
  cJSON_ArrayForEach(j, cJSON_GetObjectItem(r, "items")) {
    const char *eid = jstr(j, "episode_id"), *aid = jstr(j, "anime_id");
    if (!safe_id(eid) || !safe_id(aid))
      continue;
    int k = -1;
    for (int i = 0; i < library.history_count; i++)
      if (!strcmp(eid, library.history[i].episode_id))
        k = i;
    if (k >= 0 && library.history[k].dirty)
      continue;
    storage_history(aid, eid, jint(j, "position"), jint(j, "duration"));
    for (int i = 0; i < library.history_count; i++)
      if (!strcmp(eid, library.history[i].episode_id))
        library.history[i].dirty = 0;
  }
  storage_save_library();
  filter();
}
static void completed(void) {
  if (job.state != 3)
    return;
  int kind = job.kind, index = job.index, desired = job.desired, status = job.status;
  if (status == 404 && ((kind == J_FAV_WRITE && !desired) || (kind == J_HIST_WRITE && desired < 0)))
    status = 200;
  job.state = 0;
  screen.busy = 0;
  if (kind == J_LOGOUT && status == 401) {
    settings.revocation_token[0] = 0;
    storage_save_settings();
    message("이전 세션은 이미 만료 또는 폐기되었습니다.");
    next_sync = 0;
    return;
  }
  if (status < 200 || status >= 300) {
    screen.online = status >= 200 && status < 600;
    screen.wifi_connected = status > 0;
    if (status == 401) {
      message("세션 만료 또는 폐기: 다시 로그인하세요.");
      settings.session[0] = 0;
      storage_set_user("");
      storage_save_settings();
      screen.selected = 0;
      filter();
    } else if (kind == J_LOGOUT)
      message("오프라인: 서버 폐기는 재연결 시 재시도합니다.");
    else if (net_error()[0])
      message(net_error());
    else
      message("연결 실패 / 로컬 캐시를 계속 사용합니다.");
    next_sync = sceKernelGetSystemTimeWide() + 10000000;
    return;
  }
  screen.online = 1;
  screen.wifi_connected = 1;
  cJSON *r = kind == J_DOWNLOAD ? NULL : cJSON_Parse(job.response);
  if (kind == J_CATALOG) {
    if (catalog_parse(job.response) >= 0) {
      storage_save_cache(job.response);
      filter();
      message("서버 카탈로그를 갱신했습니다.");
    } else
      message("잘못된 서버 응답: 기존 카탈로그 유지");
  } else if (kind == J_QR && r) {
    snprintf(qr_id, sizeof qr_id, "%s", jstr(r, "id"));
    snprintf(poll_token, sizeof poll_token, "%s", jstr(r, "poll_token"));
    snprintf(screen.qr_url, sizeof screen.qr_url, "%s", jstr(r, "approval_url"));
    snprintf(screen.qr_code, sizeof screen.qr_code, "%s", jstr(r, "user_code"));
    int ttl = jint(r, "expires_in");
    screen.qr_until = sceKernelGetSystemTimeWide() +
                      (unsigned long long)(ttl > 0 && ttl <= 180 ? ttl : 150) * 1000000;
    next_poll = 0;
    message("스마트폰으로 스캔하고 명시적으로 승인하세요.");
  } else if (kind == J_POLL && r) {
    const char *session = jstr(r, "session_token"), *status_s = jstr(r, "status");
    if (*session) {
      snprintf(settings.session, sizeof settings.session, "%s", session);
      screen.qr_url[0] = qr_id[0] = poll_token[0] = 0;
      storage_save_settings();
      screen.view = VIEW_MAIN;
      screen.tab = 0;
      submit(J_ME, "GET", "/api/v1/me", NULL, settings.session, 0, 0);
      message("기기 승인을 확인했습니다.");
    } else if (!strcmp(status_s, "expired") || !strcmp(status_s, "cancelled") ||
               !strcmp(status_s, "rejected") || !strcmp(status_s, "consumed")) {
      screen.qr_url[0] = qr_id[0] = poll_token[0] = 0;
      message("요청 종료: 동그라미로 새 QR을 발급하세요.");
    }
  } else if (kind == J_CANCEL) {
    screen.qr_url[0] = qr_id[0] = poll_token[0] = 0;
    message("일회용 인증 요청을 취소했습니다.");
  } else if (kind == J_ME && r) {
    const char *id = jstr(cJSON_GetObjectItem(r, "user"), "id");
    if (safe_id(id)) {
      storage_set_user(id);
      storage_save_settings();
      screen.selected = 0;
      filter();
      sync_stage = 1;
      next_sync = 0;
      message("로그인 완료: 계정별 보관함을 사용합니다.");
    } else {
      settings.session[0] = 0;
      storage_set_user("");
      storage_save_settings();
      screen.selected = 0;
      filter();
      message("잘못된 사용자 응답: 로그인 폐기");
    }
  } else if (kind == J_EPISODES) {
    if (index == screen.detail) {
      int n = episodes_parse(job.response, screen.episodes, MAX_EPISODES);
      if (n >= 0) {
        screen.episode_count = n;
        if (screen.episode_selected >= n)
          screen.episode_selected = 0;
      }
    }
    if (index >= 0 && index < anime_count && safe_id(anime[index].id)) {
      char path[160];
      snprintf(path, sizeof path, "cache/episodes_%s.json", anime[index].id);
      FILE *f = fopen(path, "wb");
      if (f) {
        fwrite(job.response, 1, strlen(job.response), f);
        fclose(f);
      }
    }
  } else if (kind == J_SEARCH && r) {
    int n = 0;
    cJSON *j;
    cJSON_ArrayForEach(j, cJSON_GetObjectItem(r, "items")) {
      const char *id = jstr(j, "id");
      for (int i = 0; i < anime_count && n < MAX_ANIME; i++)
        if (!strcmp(id, anime[i].id))
          screen.filtered[n++] = i;
    }
    screen.filtered_count = n;
    screen.selected = 0;
    message("서버 검색 결과 / 캐시 내 작품 표시");
  } else if (kind == J_FAVORITES && r) {
    merge_favorites(r);
    sync_stage = 2;
  } else if (kind == J_HISTORY && r) {
    merge_history(r);
    sync_stage = 0;
    message("보관함 · 시청 기록을 동기화했습니다.");
  } else if (kind == J_FAV_WRITE && index < library.favorite_count) {
    if (library.favorites[index].active == desired)
      library.favorites[index].dirty = 0;
    storage_save_library();
  } else if (kind == J_HIST_WRITE && index < library.history_count) {
    if (desired < 0) {
      memmove(&library.history[index], &library.history[index + 1],
              (library.history_count - index - 1) * sizeof library.history[0]);
      library.history_count--;
    } else if (library.history[index].dirty > 0 && library.history[index].position == desired)
      library.history[index].dirty = 0;
    storage_save_library();
  } else if (kind == J_LOGOUT) {
    settings.revocation_token[0] = 0;
    storage_save_settings();
    message("로그아웃 및 서버 세션 폐기를 완료했습니다.");
  } else if (kind == J_DOWNLOAD) {
    message("HTTPS 다운로드 완료: 로컬 버퍼에서 재생합니다.");
    play("cache/network-test.amv", 0);
  }
  cJSON_Delete(r);
}
static void sync(void) {
  if (job.state)
    return;
  unsigned long long now = sceKernelGetSystemTimeWide();
  if (screen.view == VIEW_LOGIN && qr_id[0] && now < screen.qr_until && now >= next_poll) {
    char path[320];
    snprintf(path, sizeof path, "/api/v1/auth/qr/status?id=%s&poll_token=%s", qr_id, poll_token);
    submit(J_POLL, "GET", path, NULL, NULL, 0, 0);
    next_poll = now + 2500000;
    return;
  }
  if (settings.revocation_token[0] && now >= next_sync) {
    submit(J_LOGOUT, "POST", "/api/v1/auth/logout", "{}", settings.revocation_token, 0, 0);
    next_sync = now + 15000000;
    return;
  }
  if (!settings.session[0] || now < next_sync)
    return;
  if (!settings.user_id[0]) {
    submit(J_ME, "GET", "/api/v1/me", NULL, settings.session, 0, 0);
    next_sync = now + 10000000;
    return;
  }
  char path[192], body[512];
  for (int i = 0; i < library.favorite_count; i++)
    if (library.favorites[i].dirty) {
      struct Favorite *f = &library.favorites[i];
      if (f->active) {
        snprintf(body, sizeof body, "{\"anime_id\":\"%s\"}", f->anime_id);
        submit(J_FAV_WRITE, "POST", "/api/v1/me/favorites", body, settings.session, i, 1);
      } else {
        snprintf(path, sizeof path, "/api/v1/me/favorites/%s", f->anime_id);
        submit(J_FAV_WRITE, "DELETE", path, NULL, settings.session, i, 0);
      }
      return;
    }
  for (int i = 0; i < library.history_count; i++)
    if (library.history[i].dirty) {
      struct History *h = &library.history[i];
      if (h->dirty < 0) {
        snprintf(path, sizeof path, "/api/v1/me/history/%s", h->episode_id);
        submit(J_HIST_WRITE, "DELETE", path, NULL, settings.session, i, -1);
      } else {
        snprintf(body, sizeof body,
                 "{\"anime_id\":\"%s\",\"episode_id\":\"%s\",\"position\":%d,"
                 "\"duration\":%d}",
                 h->anime_id, h->episode_id, h->position, h->duration);
        submit(J_HIST_WRITE, "POST", "/api/v1/me/history", body, settings.session, i, h->position);
      }
      return;
    }
  if (sync_stage == 1)
    submit(J_FAVORITES, "GET", "/api/v1/me/favorites", NULL, settings.session, 0, 0);
  else if (sync_stage == 2)
    submit(J_HISTORY, "GET", "/api/v1/me/history", NULL, settings.session, 0, 0);
  else
    next_sync = now + 5000000;
}
static void settings_action(int direction, int activate) {
  int i = screen.setting;
  if (i >= 1 && i <= 3) {
    int *d = i == 1   ? &settings.analog_deadzone
             : i == 2 ? &settings.repeat_delay
                      : &settings.repeat_rate;
    int step = i == 1 ? 5 : i == 2 ? 50 : 10;
    int lo = i == 1 ? 20 : i == 2 ? 150 : 60;
    int hi = i == 1 ? 100 : i == 2 ? 700 : 300;
    *d += direction * step;
    if (*d < lo)
      *d = lo;
    if (*d > hi)
      *d = hi;
    storage_save_settings();
    return;
  }
  if (!activate)
    return;
  if (i == 0) {
    open_netconf();
    return;
  }
  if (i == 4)
    submit(J_CATALOG, "GET", "/api/v1/psp/catalog", NULL, NULL, 0, 0);
  else if (i == 5)
    request_qr();
  else if (i == 6) {
    if (!settings.session[0])
      message("로그인 후 서버 동기화를 사용하세요.");
    else {
      sync_stage = 1;
      next_sync = 0;
      message("서버 동기화 요청");
    }
  } else if (i == 7)
    begin_logout();
  else if (i == 8) {
    if (!anime_count)
      return;
    screen.detail = 0;
    episodes_local(0);
    play("assets/test.amv", 0);
  }
}
static void handle(unsigned p) {
  if (screen.view == VIEW_LOGIN) {
    if (p & PSP_CTRL_CROSS) {
      if (qr_id[0] && !job.state) {
        char path[320];
        snprintf(path, sizeof path, "/api/v1/auth/qr/cancel?id=%s&poll_token=%s", qr_id,
                 poll_token);
        submit(J_CANCEL, "POST", path, "{}", NULL, 0, 0);
      } else if (job.state) {
        net_cancel();
        message("연결 취소 중: 잠시 뒤 X로 요청을 폐기하세요.");
        return;
      }
      screen.qr_url[0] = 0;
      screen.view = VIEW_MAIN;
    }
    if ((p & PSP_CTRL_CIRCLE) &&
        (!qr_id[0] || (unsigned long long)sceKernelGetSystemTimeWide() >= screen.qr_until))
      request_qr();
    return;
  }
  if (screen.view == VIEW_OPTIONS) {
    if (p & PSP_CTRL_UP)
      screen.option = (screen.option + 2) % 3;
    if (p & PSP_CTRL_DOWN)
      screen.option = (screen.option + 1) % 3;
    int d = (p & PSP_CTRL_RIGHT) ? 1 : (p & PSP_CTRL_LEFT) ? -1 : 0;
    if (d) {
      if (screen.option == 0)
        screen.genre_index = (screen.genre_index + d + 9) % 9;
      if (screen.option == 2)
        screen.type_index = (screen.type_index + d + 4) % 4;
      if (screen.option == 1) {
        if (!screen.year_filter)
          screen.year_filter = 2026;
        else
          screen.year_filter += d;
        if (screen.year_filter < 1990 || screen.year_filter > 2026)
          screen.year_filter = 0;
      }
    }
    if (p & PSP_CTRL_SQUARE) {
      screen.genre_index = screen.type_index = screen.year_filter = 0;
    }
    if (p & (PSP_CTRL_CIRCLE | PSP_CTRL_CROSS)) {
      screen.view = VIEW_MAIN;
      filter();
    }
    return;
  }
  if (screen.view == VIEW_KEYBOARD) {
    int n = keyboard_count(&screen.keyboard);
    if (p & PSP_CTRL_LEFT)
      screen.keyboard.index = (screen.keyboard.index + n - 1) % n;
    if (p & PSP_CTRL_RIGHT)
      screen.keyboard.index = (screen.keyboard.index + 1) % n;
    if (p & PSP_CTRL_UP)
      screen.keyboard.index = (screen.keyboard.index + n - 10) % n;
    if (p & PSP_CTRL_DOWN)
      screen.keyboard.index = (screen.keyboard.index + 10) % n;
    if (p & PSP_CTRL_CIRCLE)
      keyboard_accept(&screen.keyboard, screen.query, sizeof screen.query);
    if (p & PSP_CTRL_CROSS) {
      if (screen.keyboard.stage)
        screen.keyboard.stage = screen.keyboard.index = 0;
      else if (screen.query[0])
        keyboard_delete(screen.query);
      else
        screen.view = VIEW_MAIN;
    }
    if (p & PSP_CTRL_SQUARE) {
      screen.keyboard.mode ^= 1;
      screen.keyboard.index = screen.keyboard.stage = 0;
    }
    if (p & PSP_CTRL_SELECT)
      screen.view = VIEW_OPTIONS;
    if (p & PSP_CTRL_START) {
      screen.view = VIEW_MAIN;
      filter();
      search_server();
    }
    return;
  }
  if (screen.view == VIEW_INFO) {
    if (p & (PSP_CTRL_CROSS | PSP_CTRL_TRIANGLE))
      screen.view = VIEW_DETAIL;
    return;
  }
  if (screen.view == VIEW_DETAIL) {
    if (p & PSP_CTRL_CROSS) {
      screen.view = VIEW_MAIN;
      filter();
    }
    if (p & PSP_CTRL_LEFT)
      screen.action = (screen.action + 3) % 4;
    if (p & PSP_CTRL_RIGHT)
      screen.action = (screen.action + 1) % 4;
    if (screen.episode_count) {
      if (p & PSP_CTRL_UP)
        screen.episode_selected =
            (screen.episode_selected + screen.episode_count - 1) % screen.episode_count;
      if (p & PSP_CTRL_DOWN)
        screen.episode_selected = (screen.episode_selected + 1) % screen.episode_count;
    }
    if (p & PSP_CTRL_TRIANGLE)
      screen.view = VIEW_INFO;
    if (p & PSP_CTRL_CIRCLE) {
      if (screen.action < 2)
        play("assets/test.amv", screen.action == 1);
      else if (screen.action == 2) {
        storage_toggle_favorite(anime[screen.detail].id);
        message(storage_favorite(anime[screen.detail].id) ? "보관함 추가 / 동기화 대기"
                                                          : "보관함 삭제 / 동기화 대기");
      } else {
        screen.episode_selected =
            (screen.episode_selected + 1) % (screen.episode_count ? screen.episode_count : 1);
      }
    }
    if (p & PSP_CTRL_SQUARE) {
      if (!job.state && screen.episode_count)
        submit(J_DOWNLOAD, "GET", screen.episodes[screen.episode_selected].video_url, NULL, NULL, 0,
               0);
      else
        message("네트워크 작업이 끝난 후 재시도하세요.");
    }
    return;
  }
  if (p & PSP_CTRL_LTRIGGER) {
    screen.tab = (screen.tab + 5) % 6;
    screen.selected = 0;
    filter();
  }
  if (p & PSP_CTRL_RTRIGGER) {
    screen.tab = (screen.tab + 1) % 6;
    screen.selected = 0;
    filter();
  }
  if (p & PSP_CTRL_START) {
    if (screen.tab == 2)
      screen.view = VIEW_KEYBOARD;
    else
      screen.tab = 5;
    filter();
  }
  if (p & PSP_CTRL_SELECT) {
    if (screen.tab == 2)
      screen.view = VIEW_OPTIONS;
    else {
      screen.genre_index = (screen.genre_index + 1) % 9;
      screen.selected = 0;
      filter();
    }
  }
  if (screen.tab == 5) {
    if (p & PSP_CTRL_UP)
      screen.setting = (screen.setting + 8) % 9;
    if (p & PSP_CTRL_DOWN)
      screen.setting = (screen.setting + 1) % 9;
    if (p & PSP_CTRL_LEFT)
      settings_action(-1, 0);
    if (p & PSP_CTRL_RIGHT)
      settings_action(1, 0);
    if (p & PSP_CTRL_CIRCLE)
      settings_action(0, 1);
    if (p & PSP_CTRL_CROSS) {
      screen.tab = 0;
      filter();
    }
    return;
  }
  if (p & PSP_CTRL_LEFT)
    screen.selected--;
  if (p & PSP_CTRL_RIGHT)
    screen.selected++;
  if (p & PSP_CTRL_UP)
    screen.selected -= 5;
  if (p & PSP_CTRL_DOWN)
    screen.selected += 5;
  if (screen.selected < 0)
    screen.selected = 0;
  if (screen.selected >= screen.filtered_count)
    screen.selected = screen.filtered_count ? screen.filtered_count - 1 : 0;
  if (p & (PSP_CTRL_CIRCLE | PSP_CTRL_TRIANGLE))
    open_detail();
  if ((p & PSP_CTRL_SQUARE) && screen.filtered_count) {
    struct Anime *a = &anime[screen.filtered[screen.selected]];
    if (screen.tab == 4) {
      storage_clear_history(a->id);
      message("기록 삭제 / 동기화 대기");
    } else {
      storage_toggle_favorite(a->id);
      message("보관함 변경 / 네트워크 연결 시 동기화");
    }
    filter();
  }
  if (p & PSP_CTRL_CROSS) {
    screen.tab = 0;
    screen.genre_index = 0;
    filter();
  }
}
static void auth_state_tests(void) {
  int failures = 0;
  storage_set_user("new-account");
  if (!storage_favorite("a002"))
    storage_toggle_favorite("a002");
  snprintf(settings.session, sizeof settings.session, "new-session");
  snprintf(settings.revocation_token, sizeof settings.revocation_token, "old-invalid");
  job.kind = J_LOGOUT;
  job.status = 401;
  job.state = 3;
  completed();
  if (strcmp(settings.session, "new-session") || settings.revocation_token[0])
    failures++;
  storage_set_user("");
  next_sync = 0;
  sync();
  if (job.kind != J_ME || job.state != 1)
    failures++;
  job.status = 200;
  snprintf(job.response, sizeof job.response, "{\"user\":{\"id\":\"new-account\"}}");
  job.state = 3;
  screen.tab = 3;
  completed();
  if (strcmp(settings.user_id, "new-account") || screen.filtered_count != 1)
    failures++;
  job.kind = J_FAVORITES;
  job.status = 401;
  job.state = 3;
  completed();
  if (settings.session[0] || settings.user_id[0] || screen.filtered_count != 0)
    failures++;
  printf("ANIMORI_AUTHSTATE checks=4 failures=%d\n", failures);
  screen.tab = 0;
  filter();
  job.state = 0;
}
extern int native_selftest(void);
static void autotest(const char *mode, int frame) {
  if (!strcmp(mode, "selftest")) {
    if (frame == 20) {
      native_selftest();
      auth_state_tests();
    }
    if (frame == 90)
      running = 0;
    return;
  }
  if (!strcmp(mode, "player") || !strcmp(mode, "resume")) {
    if (frame == 20) {
      screen.detail = 0;
      episodes_local(0);
      printf("ANIMORI_PLAYER_START\n");
      if (!strcmp(mode, "resume"))
        storage_history(anime[0].id, screen.episodes[0].id, 3, 8);
      play("assets/test.amv", !strcmp(mode, "resume"));
      printf("ANIMORI_PLAYER_END position=%d\n",
             library.history_count ? library.history[0].position : -1);
    }
    if (frame == 80)
      running = 0;
    return;
  }
  if (!strcmp(mode, "detail")) {
    if (frame == 20) {
      screen.detail = 0;
      screen.view = VIEW_DETAIL;
      episodes_local(0);
    }
    if (frame == 90)
      running = 0;
    return;
  }
  if (!strcmp(mode, "search")) {
    if (frame == 20) {
      screen.tab = 2;
      snprintf(screen.query, sizeof screen.query, "Sky");
      filter();
      printf("ANIMORI_SEARCH count=%d\n", screen.filtered_count);
      screen.view = VIEW_KEYBOARD;
    }
    if (frame == 90)
      running = 0;
    return;
  }
  if (!strcmp(mode, "library")) {
    if (frame == 20) {
      storage_toggle_favorite(anime[0].id);
      screen.tab = 3;
      filter();
      printf("ANIMORI_LIBRARY count=%d\n", screen.filtered_count);
    }
    if (frame == 90)
      running = 0;
    return;
  }
  if (frame == 90)
    running = 0;
}
int main(void) {
  int cb = sceKernelCreateThread("Animori Callbacks", callbacks, 0x11, 0x1000, 0, NULL);
  if (cb >= 0)
    sceKernelStartThread(cb, 0, NULL);
  sceCtrlSetSamplingCycle(0);
  sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
  scePowerSetClockFrequency(333, 333, 166);
  storage_init();
  storage_load_cache();
  render_init();
  memset(&screen, 0, sizeof screen);
  filter();
  message("자체 테스트 카탈로그 / L/R 메뉴 / 세모 상세");
  char mode[32] = "";
  FILE *f = fopen("autotest.txt", "r");
  if (f) {
    fgets(mode, sizeof mode, f);
    mode[strcspn(mode, "\r\n")] = 0;
    fclose(f);
  }
  int thread = -1;
  if (!mode[0]) {
    thread = sceKernelCreateThread("Animori Network", worker, 0x18, 192 * 1024,
                                   PSP_THREAD_ATTR_USER, NULL);
    if (thread >= 0)
      sceKernelStartThread(thread, 0, NULL);
    if (settings.session[0])
      submit(J_ME, "GET", "/api/v1/me", NULL, settings.session, 0, 0);
  }
  printf("ANIMORI_BOOT catalog=%d native=PSPSDK\n", anime_count);
  int frame = 0;
  while (running) {
    if (netconf_active) {
      update_netconf();
      sceDisplayWaitVblankStart();
      continue;
    }
    completed();
    if (!mode[0])
      sync();
    handle(input_poll());
    if (netconf_active) {
      update_netconf();
      sceDisplayWaitVblankStart();
      continue;
    }
    if (mode[0])
      autotest(mode, frame);
    screen_draw(&screen);
    if (mode[0] && strcmp(mode, "player") && frame == 70)
      sceIoDevctl("emulator:", 0x20, NULL, 0, NULL, 0);
    frame++;
    if ((frame % 600) == 0)
      scePowerTick(0);
  }
  net_cancel();
  storage_save_library();
  storage_save_settings();
  render_shutdown();
  printf("ANIMORI_EXIT frames=%d\n", frame);
  sceKernelExitGame();
  return 0;
}
