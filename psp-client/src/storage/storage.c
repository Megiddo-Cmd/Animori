#include "app.h"
#include <ctype.h>
#include <pspiofilemgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
struct Settings settings;
struct Library library;
#define SET_MAGIC 0x31534d41u
#define LIB_MAGIC 0x314c4d41u
#define DEFAULT_API_URL "https://animori-api.vercel.app"
static int is_placeholder_server_url(const char *url) {
  return !strcmp(url, "https://YOUR-SERVER.example") ||
         !strcmp(url, "https://YOUR-SEVER.example") ||
         !strcmp(url, "https://animori.example.com");
}
static char library_path[160];
static int save(const char *path, const void *data, size_t size) {
  char temp[192], backup[192];
  snprintf(temp, sizeof temp, "%s.tmp", path);
  snprintf(backup, sizeof backup, "%s.bak", path);
  FILE *f = fopen(temp, "wb");
  if (!f)
    return -1;
  int ok = fwrite(data, 1, size, f) == size && fflush(f) == 0;
  if (fclose(f) != 0)
    ok = 0;
  if (!ok) {
    remove(temp);
    return -1;
  }
  FILE *old = fopen(path, "rb");
  int had_old = old != NULL;
  if (old)
    fclose(old);
  if (had_old) {
    remove(backup);
    if (rename(path, backup) != 0) {
      remove(temp);
      return -1;
    }
  }
  if (rename(temp, path) != 0) {
    if (had_old)
      rename(backup, path);
    remove(temp);
    return -1;
  }
  remove(backup);
  return 0;
}
static int load(const char *path, void *data, size_t size) {
  FILE *f = fopen(path, "rb");
  if (!f) {
    char backup[192];
    snprintf(backup, sizeof backup, "%s.bak", path);
    f = fopen(backup, "rb");
  }
  if (!f)
    return -1;
  int ok = fread(data, 1, size, f) == size && fgetc(f) == EOF;
  fclose(f);
  return ok ? 0 : -1;
}
void storage_set_user(const char *id) {
  storage_save_library();
  char safe[64];
  int n = 0;
  for (; id && *id && n < 63; id++)
    if (isalnum((unsigned char)*id) || *id == '-')
      safe[n++] = *id;
  safe[n] = 0;
  snprintf(settings.user_id, sizeof settings.user_id, "%s", safe);
  snprintf(library_path, sizeof library_path, "data/library_%s.bin", n ? safe : "guest");
  memset(&library, 0, sizeof library);
  if (load(library_path, &library, sizeof library) < 0 || library.magic != LIB_MAGIC ||
      library.version != 1 || library.favorite_count < 0 || library.favorite_count > MAX_LIBRARY ||
      library.history_count < 0 || library.history_count > MAX_LIBRARY) {
    memset(&library, 0, sizeof library);
    library.magic = LIB_MAGIC;
    library.version = 1;
  }
  for (int i = 0; i < library.favorite_count; i++)
    library.favorites[i].anime_id[31] = 0;
  for (int i = 0; i < library.history_count; i++) {
    library.history[i].anime_id[31] = 0;
    library.history[i].episode_id[63] = 0;
    if (library.history[i].position < 0)
      library.history[i].position = 0;
  }
}
void storage_init(void) {
  sceIoMkdir("data", 0777);
  sceIoMkdir("cache", 0777);
  int settings_changed = 0;
  memset(&settings, 0, sizeof settings);
  if (load("data/settings.bin", &settings, sizeof settings) < 0 || settings.magic != SET_MAGIC ||
      settings.version != 1) {
    memset(&settings, 0, sizeof settings);
    settings.magic = SET_MAGIC;
    settings.version = 1;
    snprintf(settings.base_url, sizeof settings.base_url, "%s", DEFAULT_API_URL);
    settings.wifi_profile = 1;
    settings.analog_deadzone = 40;
    settings.repeat_delay = 350;
    settings.repeat_rate = 120;
    settings.transition_frames = 3;
    settings_changed = 1;
  }
  settings.base_url[255] = 0;
  if (!settings.base_url[0] || is_placeholder_server_url(settings.base_url)) {
    snprintf(settings.base_url, sizeof settings.base_url, "%s", DEFAULT_API_URL);
    settings_changed = 1;
  }
  settings.session[127] = 0;
  settings.revocation_token[127] = 0;
  settings.user_id[63] = 0;
  if (settings.wifi_profile < 1 || settings.wifi_profile > 10)
    settings.wifi_profile = 1;
  if (settings.analog_deadzone < 20 || settings.analog_deadzone > 100)
    settings.analog_deadzone = 40;
  if (settings.repeat_delay < 150 || settings.repeat_delay > 700)
    settings.repeat_delay = 350;
  if (settings.repeat_rate < 60 || settings.repeat_rate > 300)
    settings.repeat_rate = 120;
  FILE *f = fopen("server.txt", "rb");
  if (f) {
    char line[256];
    if (fgets(line, sizeof line, f)) {
      line[strcspn(line, "\r\n")] = 0;
      if (!strncmp(line, "https://", 8)) {
        const char *configured_url = is_placeholder_server_url(line) ? DEFAULT_API_URL : line;
        if (strcmp(settings.base_url, configured_url)) {
          snprintf(settings.base_url, sizeof settings.base_url, "%s", configured_url);
          settings_changed = 1;
        }
      }
    }
    fclose(f);
  }
  if (settings_changed)
    storage_save_settings();
  char id[64];
  snprintf(id, sizeof id, "%s", settings.session[0] ? settings.user_id : "");
  storage_set_user(id);
}
int storage_save_settings(void) { return save("data/settings.bin", &settings, sizeof settings); }
int storage_save_library(void) {
  if (!library_path[0])
    return 0;
  return save(library_path, &library, sizeof library);
}
void storage_load_cache(void) {
  FILE *f = fopen("cache/catalog.json", "rb");
  if (!f)
    f = fopen("assets/catalog.json", "rb");
  if (!f)
    return;
  char *buf = malloc(API_CAP);
  if (buf) {
    size_t n = fread(buf, 1, API_CAP - 1, f);
    buf[n] = 0;
    catalog_parse(buf);
    free(buf);
  }
  fclose(f);
}
void storage_save_cache(const char *json) { save("cache/catalog.json", json, strlen(json)); }
int storage_favorite(const char *id) {
  for (int i = 0; i < library.favorite_count; i++)
    if (!strcmp(id, library.favorites[i].anime_id))
      return library.favorites[i].active;
  return 0;
}
void storage_toggle_favorite(const char *id) {
  for (int i = 0; i < library.favorite_count; i++)
    if (!strcmp(id, library.favorites[i].anime_id)) {
      library.favorites[i].active ^= 1;
      library.favorites[i].dirty = 1;
      storage_save_library();
      return;
    }
  if (library.favorite_count < MAX_LIBRARY) {
    struct Favorite *f = &library.favorites[library.favorite_count++];
    snprintf(f->anime_id, sizeof f->anime_id, "%s", id);
    f->active = f->dirty = 1;
    storage_save_library();
  }
}
void storage_history(const char *aid, const char *eid, int position, int duration) {
  int k = -1;
  for (int i = 0; i < library.history_count; i++)
    if (!strcmp(eid, library.history[i].episode_id))
      k = i;
  if (k < 0) {
    if (library.history_count >= MAX_LIBRARY) {
      k = 0;
      for (int i = 1; i < MAX_LIBRARY; i++)
        if (library.history[i].stamp < library.history[k].stamp)
          k = i;
    } else
      k = library.history_count++;
  }
  struct History *h = &library.history[k];
  snprintf(h->anime_id, sizeof h->anime_id, "%s", aid);
  snprintf(h->episode_id, sizeof h->episode_id, "%s", eid);
  h->position = position < 0 ? 0 : position;
  h->duration = duration < 1 ? 1 : duration;
  if (h->position > h->duration)
    h->position = h->duration;
  h->dirty = 1;
  h->stamp = (uint32_t)time(NULL);
  storage_save_library();
}
int storage_resume(const char *eid) {
  for (int i = 0; i < library.history_count; i++)
    if (!strcmp(eid, library.history[i].episode_id))
      return library.history[i].position;
  return 0;
}
void storage_clear_history(const char *aid) {
  for (int i = 0; i < library.history_count; i++)
    if (!strcmp(aid, library.history[i].anime_id)) {
      library.history[i].dirty = -1;
      library.history[i].position = 0;
    }
  storage_save_library();
}
