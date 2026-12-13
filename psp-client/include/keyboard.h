#ifndef ANIMORI_KEYBOARD_H
#define ANIMORI_KEYBOARD_H
struct Keyboard {
  int mode, stage, index, initial, vowel;
};
int keyboard_count(const struct Keyboard *k);
const char *keyboard_key(const struct Keyboard *k, int i);
void keyboard_accept(struct Keyboard *k, char *out, int cap);
void keyboard_delete(char *out);
#endif
