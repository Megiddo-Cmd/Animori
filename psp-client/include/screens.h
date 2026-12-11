#ifndef ANIMORI_SCREENS_H
#define ANIMORI_SCREENS_H
#include "app.h"
#include "keyboard.h"
#define VIEW_MAIN 0
#define VIEW_DETAIL 1
#define VIEW_KEYBOARD 2
#define VIEW_OPTIONS 3
#define VIEW_LOGIN 4
#define VIEW_INFO 5
struct ScreenState {
  int view, tab, selected, detail, action, setting, filtered[MAX_ANIME], filtered_count,
      genre_index, year_filter, type_index, option;
  struct Keyboard keyboard;
  char query[96], message[160], qr_url[512], qr_code[16];
  unsigned long long qr_until;
  int online, busy, wifi_connected;
  struct Episode episodes[MAX_EPISODES];
  int episode_count, episode_selected;
};
void screen_draw(struct ScreenState *s);
#endif
