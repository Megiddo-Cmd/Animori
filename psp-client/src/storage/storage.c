#include "app.h"
#include <pspiofilemgr.h>
#include <stdio.h>
#include <string.h>

struct Settings settings;

#define SETTINGS_MAGIC 0x42534d41u
#define SETTINGS_VERSION 2u
#define SETTINGS_PATH "data/settings.bin"

static int persist_settings(void) {
  const char *temporary = "data/settings.bin.tmp";
  const char *backup = "data/settings.bin.bak";
  FILE *file = fopen(temporary, "wb");
  int ok;
  if (!file)
    return -1;
  ok = fwrite(&settings, 1, sizeof(settings), file) == sizeof(settings) && fflush(file) == 0;
  if (fclose(file) != 0)
    ok = 0;
  if (!ok) {
    remove(temporary);
    return -1;
  }
  FILE *old = fopen(SETTINGS_PATH, "rb");
  int had_old = old != NULL;
  if (old)
    fclose(old);
  if (had_old) {
    remove(backup);
    if (rename(SETTINGS_PATH, backup) != 0) {
      remove(temporary);
      return -1;
    }
  }
  if (rename(temporary, SETTINGS_PATH) != 0) {
    if (had_old)
      rename(backup, SETTINGS_PATH);
    remove(temporary);
    return -1;
  }
  remove(backup);
  return 0;
}

int storage_save_settings(void) { return persist_settings(); }

static int load_settings(void) {
  FILE *file = fopen(SETTINGS_PATH, "rb");
  if (!file)
    return -1;
  int ok = fread(&settings, 1, sizeof(settings), file) == sizeof(settings) && fgetc(file) == EOF;
  fclose(file);
  if (!ok || settings.magic != SETTINGS_MAGIC || settings.version != SETTINGS_VERSION)
    return -1;
  return 0;
}

void storage_init(void) {
  int changed = 0;
  sceIoMkdir("data", 0777);
  memset(&settings, 0, sizeof(settings));
  if (load_settings() < 0) {
    memset(&settings, 0, sizeof(settings));
    settings.magic = SETTINGS_MAGIC;
    settings.version = SETTINGS_VERSION;
    settings.wifi_profile = 1;
    settings.analog_deadzone = 40;
    settings.repeat_delay = 350;
    settings.repeat_rate = 120;
    settings.transition_frames = 3;
    changed = 1;
  }
  settings.base_url[sizeof(settings.base_url) - 1] = 0;
  /* Old releases stored API origins and authentication tokens in this file.
   * The version/size mismatch resets the file without importing that state. */
  if (settings.base_url[0] && strncmp(settings.base_url, "http://", 7) != 0) {
    settings.base_url[0] = 0;
    changed = 1;
  }
  if (settings.wifi_profile < 1 || settings.wifi_profile > 10) {
    settings.wifi_profile = 1;
    changed = 1;
  }
  if (settings.analog_deadzone < 20 || settings.analog_deadzone > 100) {
    settings.analog_deadzone = 40;
    changed = 1;
  }
  if (settings.repeat_delay < 150 || settings.repeat_delay > 700) {
    settings.repeat_delay = 350;
    changed = 1;
  }
  if (settings.repeat_rate < 60 || settings.repeat_rate > 300) {
    settings.repeat_rate = 120;
    changed = 1;
  }
  FILE *file = fopen("server.txt", "rb");
  if (file) {
    char line[256];
    if (fgets(line, sizeof(line), file)) {
      line[strcspn(line, "\r\n")] = 0;
      if (!strncmp(line, "http://", 7) && strcmp(settings.base_url, line) != 0) {
        snprintf(settings.base_url, sizeof(settings.base_url), "%s", line);
        changed = 1;
      }
    }
    fclose(file);
  }
  if (changed)
    storage_save_settings();
}
