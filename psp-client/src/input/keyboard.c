#include "keyboard.h"
#include <string.h>

static const char *layouts[] = {
    "abcdefghijklmnopqrstuvwxyz0123456789-._/:?&=%+#@ ",
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._/:?&=%+#@ ",
    "!$'()*+,;[]{}~\"<>^`|\\"};

int keyboard_count(const struct Keyboard *k) {
  if (!k || k->mode < 0 || k->mode > 2)
    return 0;
  return (int)strlen(layouts[k->mode]);
}

const char *keyboard_key(const struct Keyboard *k, int i) {
  static char c[2];
  int count = keyboard_count(k);
  if (i < 0 || i >= count)
    return "";
  c[0] = layouts[k->mode][i];
  c[1] = 0;
  return c;
}

void keyboard_accept(struct Keyboard *k, char *out, int cap) {
  size_t n;
  const char *key;
  if (!k || !out || cap < 2)
    return;
  n = strlen(out);
  key = keyboard_key(k, k->index);
  if (key[0] && n + 1 < (size_t)cap) {
    out[n] = key[0];
    out[n + 1] = 0;
  }
}

void keyboard_delete(char *out) {
  size_t n;
  if (!out || !(n = strlen(out)))
    return;
  n--;
  while (n > 0 && (((unsigned char)out[n] & 0xc0) == 0x80))
    n--;
  out[n] = 0;
}
