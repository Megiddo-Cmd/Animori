#include "keyboard.h"
#include <stdio.h>
#include <string.h>
static const char *english = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_.";
static const char *initials[] = {"ㄱ", "ㄲ", "ㄴ", "ㄷ", "ㄸ", "ㄹ", "ㅁ", "ㅂ", "ㅃ", "ㅅ",
                                 "ㅆ", "ㅇ", "ㅈ", "ㅉ", "ㅊ", "ㅋ", "ㅌ", "ㅍ", "ㅎ"};
static const char *vowels[] = {"ㅏ", "ㅐ", "ㅑ", "ㅒ", "ㅓ", "ㅔ", "ㅕ", "ㅖ", "ㅗ", "ㅘ", "ㅙ",
                               "ㅚ", "ㅛ", "ㅜ", "ㅝ", "ㅞ", "ㅟ", "ㅠ", "ㅡ", "ㅢ", "ㅣ"};
static const char *finals[] = {"-",  "ㄱ", "ㄲ", "ㄳ", "ㄴ", "ㄵ", "ㄶ", "ㄷ", "ㄹ", "ㄺ",
                               "ㄻ", "ㄼ", "ㄽ", "ㄾ", "ㄿ", "ㅀ", "ㅁ", "ㅂ", "ㅄ", "ㅅ",
                               "ㅆ", "ㅇ", "ㅈ", "ㅊ", "ㅋ", "ㅌ", "ㅍ", "ㅎ"};
int keyboard_count(const struct Keyboard *k) {
  return !k->mode ? 40 : k->stage == 0 ? 19 : k->stage == 1 ? 21 : 28;
}
const char *keyboard_key(const struct Keyboard *k, int i) {
  static char c[2];
  if (i < 0 || i >= keyboard_count(k))
    return "";
  if (!k->mode) {
    c[0] = english[i];
    c[1] = 0;
    return c;
  }
  return k->stage == 0 ? initials[i] : k->stage == 1 ? vowels[i] : finals[i];
}
void keyboard_accept(struct Keyboard *k, char *out, int cap) {
  size_t n = strlen(out);
  if (!k->mode) {
    if (n + 1 < (size_t)cap) {
      out[n] = english[k->index];
      out[n + 1] = 0;
    }
    return;
  }
  if (k->stage == 0) {
    k->initial = k->index;
    k->stage = 1;
    k->index = 0;
    return;
  }
  if (k->stage == 1) {
    k->vowel = k->index;
    k->stage = 2;
    k->index = 0;
    return;
  }
  unsigned cp = 0xac00 + (k->initial * 21 + k->vowel) * 28 + k->index;
  if (n + 3 < (size_t)cap) {
    out[n] = (char)(0xe0 | (cp >> 12));
    out[n + 1] = (char)(0x80 | ((cp >> 6) & 63));
    out[n + 2] = (char)(0x80 | (cp & 63));
    out[n + 3] = 0;
  }
  k->stage = 0;
  k->index = 0;
}
void keyboard_delete(char *out) {
  size_t n = strlen(out);
  if (!n)
    return;
  size_t i = n - 1;
  while (i > 0 && (((unsigned char)out[i] & 0xc0) == 0x80))
    i--;
  out[i] = 0;
}
