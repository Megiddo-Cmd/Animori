#include "app.h"
#include <cjson/cJSON.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
struct Anime anime[MAX_ANIME];
int anime_count;
static void str(cJSON *j, const char *k, char *out, int cap) {
  cJSON *v = cJSON_GetObjectItemCaseSensitive(j, k);
  snprintf(out, cap, "%s", cJSON_IsString(v) ? v->valuestring : "");
}
static int num(cJSON *j, const char *k) {
  cJSON *v = cJSON_GetObjectItemCaseSensitive(j, k);
  return cJSON_IsNumber(v) ? v->valueint : 0;
}
int catalog_parse(const char *json) {
  cJSON *r = cJSON_Parse(json);
  if (!r)
    return -1;
  cJSON *items = cJSON_GetObjectItemCaseSensitive(r, "items");
  if (!cJSON_IsArray(items)) {
    cJSON_Delete(r);
    return -1;
  }
  static struct Anime next[MAX_ANIME];
  int n = 0;
  cJSON *j;
  memset(next, 0, sizeof next);
  cJSON_ArrayForEach(j, items) {
    if (n >= MAX_ANIME)
      break;
    struct Anime *a = &next[n];
    str(j, "id", a->id, sizeof a->id);
    str(j, "title", a->title, sizeof a->title);
    if (!a->id[0] || !a->title[0])
      continue;
    str(j, "original_title", a->original_title, sizeof a->original_title);
    str(j, "genre", a->genre, sizeof a->genre);
    if (!a->genre[0]) {
      cJSON *g = cJSON_GetArrayItem(cJSON_GetObjectItem(j, "genres"), 0);
      if (cJSON_IsString(g))
        snprintf(a->genre, sizeof a->genre, "%s", g->valuestring);
    }
    str(j, "type", a->type, sizeof a->type);
    str(j, "studio", a->studio, sizeof a->studio);
    str(j, "synopsis", a->synopsis, sizeof a->synopsis);
    str(j, "poster_url", a->poster_url, sizeof a->poster_url);
    str(j, "episode_id", a->episode_id, sizeof a->episode_id);
    str(j, "episode_title", a->episode_title, sizeof a->episode_title);
    str(j, "video_url", a->video_url, sizeof a->video_url);
    a->year = num(j, "year");
    a->duration = num(j, "duration");
    a->season_count = num(j, "season_count");
    if (!a->season_count)
      a->season_count = cJSON_GetArraySize(cJSON_GetObjectItem(j, "seasons"));
    n++;
  }
  if (n) {
    memcpy(anime, next, sizeof anime);
    anime_count = n;
  }
  cJSON_Delete(r);
  return n;
}
int episodes_parse(const char *json, struct Episode *out, int cap) {
  cJSON *r = cJSON_Parse(json);
  if (!r)
    return -1;
  cJSON *items = cJSON_GetObjectItem(r, "items"), *j;
  if (!cJSON_IsArray(items)) {
    cJSON_Delete(r);
    return -1;
  }
  int n = 0;
  cJSON_ArrayForEach(j, items) {
    if (n >= cap)
      break;
    memset(&out[n], 0, sizeof out[n]);
    str(j, "id", out[n].id, sizeof out[n].id);
    str(j, "title", out[n].title, sizeof out[n].title);
    str(j, "video_url", out[n].video_url, sizeof out[n].video_url);
    out[n].number = num(j, "number");
    out[n].duration = num(j, "duration");
    if (out[n].id[0])
      n++;
  }
  cJSON_Delete(r);
  return n;
}
static int contains(const char *s, const char *q) {
  if (!q || !*q)
    return 1;
  size_t n = strlen(q);
  for (; *s; s++) {
    size_t i;
    for (i = 0; i < n && s[i] && tolower((unsigned char)s[i]) == tolower((unsigned char)q[i]); i++)
      ;
    if (i == n)
      return 1;
  }
  return 0;
}
int catalog_search(const char *q, const char *genre, int year, const char *type, int *out,
                   int cap) {
  int n = 0;
  for (int i = 0; i < anime_count && n < cap; i++) {
    struct Anime *a = &anime[i];
    if (!contains(a->title, q) && !contains(a->original_title, q))
      continue;
    if (genre && *genre && !contains(a->genre, genre))
      continue;
    if (year && a->year != year)
      continue;
    if (type && *type && strcasecmp(a->type, type))
      continue;
    out[n++] = i;
  }
  return n;
}
