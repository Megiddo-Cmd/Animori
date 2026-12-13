#ifndef ANIMORI_SCREENS_H
#define ANIMORI_SCREENS_H

#include "browser.h"
#include "keyboard.h"

#define VIEW_PAGE 0
#define VIEW_SETTINGS 1
#define VIEW_KEYBOARD 2
#define VIEW_PASSWORD_WARNING 3

struct ScreenState {
  int view;
  int selected_item;
  int scroll;
  int busy;
  int show_password;
  int input_target; /* 0=address, 1=proxy, 2=item index */
  int pending_form;
  struct Keyboard keyboard;
  struct BrowserDocument document;
  char url[512];
  char input[512];
  char message[160];
  int http_status;
};

void screen_draw(struct ScreenState *state);

#endif
