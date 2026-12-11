#ifndef ANIMORI_APP_H
#define ANIMORI_APP_H
#include <stdint.h>
#define MAX_ANIME 32
#define MAX_EPISODES 64
#define MAX_LIBRARY 64
#define API_CAP 65536
struct Anime {
  char id[32], title[128], original_title[128], genre[48], type[16], studio[80], synopsis[768],
      poster_url[160], episode_id[64], episode_title[160], video_url[192];
  int year, duration, season_count;
};
struct Episode {
  char id[64], title[192], video_url[192];
  int number, duration;
};
struct Settings {
  uint32_t magic, version;
  char base_url[256], session[128], revocation_token[128], user_id[64];
  int wifi_profile, analog_deadzone, repeat_delay, repeat_rate, transition_frames;
};
struct Favorite {
  char anime_id[32];
  int active, dirty;
};
struct History {
  char anime_id[32], episode_id[64];
  int position, duration, dirty;
  uint32_t stamp;
};
struct Library {
  uint32_t magic, version;
  struct Favorite favorites[MAX_LIBRARY];
  struct History history[MAX_LIBRARY];
  int favorite_count, history_count;
};
extern struct Settings settings;
extern struct Library library;
extern struct Anime anime[MAX_ANIME];
extern int anime_count;
int catalog_parse(const char *json);
int episodes_parse(const char *json, struct Episode *out, int cap);
int catalog_search(const char *q, const char *genre, int year, const char *type, int *out, int cap);
void storage_init(void);
int storage_save_settings(void);
int storage_save_library(void);
void storage_set_user(const char *id);
void storage_load_cache(void);
void storage_save_cache(const char *json);
int storage_favorite(const char *id);
void storage_toggle_favorite(const char *id);
void storage_history(const char *anime_id, const char *episode_id, int position, int duration);
int storage_resume(const char *episode_id);
void storage_clear_history(const char *anime_id);
#endif
