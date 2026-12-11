#include "app.h"
#include "keyboard.h"
#include <stdio.h>
#include <string.h>
static int failures, checks;
#define CHECK(expression)                                                                          \
  do {                                                                                             \
    checks++;                                                                                      \
    if (!(expression)) {                                                                           \
      failures++;                                                                                  \
      printf("ANIMORI_CHECK_FAIL %s\n", #expression);                                              \
    }                                                                                              \
  } while (0)
int native_selftest(void) {
  failures = checks = 0;
  int found[MAX_ANIME];
  CHECK(anime_count == 9);
  CHECK(catalog_search("Sky", "", 0, "", found, MAX_ANIME) == 1);
  CHECK(catalog_search("하늘", "", 0, "", found, MAX_ANIME) == 1);
  CHECK(catalog_search("", "Fantasy", 2023, "TV", found, MAX_ANIME) == 1);
  int count = anime_count;
  CHECK(catalog_parse("not JSON") < 0);
  CHECK(anime_count == count);
  struct Keyboard k = {1, 0, 18, 0, 0};
  char text[96] = "";
  keyboard_accept(&k, text, sizeof text);
  k.index = 0;
  keyboard_accept(&k, text, sizeof text);
  k.index = 0;
  keyboard_accept(&k, text, sizeof text);
  k.index = 2;
  keyboard_accept(&k, text, sizeof text);
  k.index = 18;
  keyboard_accept(&k, text, sizeof text);
  k.index = 8;
  keyboard_accept(&k, text, sizeof text);
  CHECK(!strcmp(text, "하늘"));
  keyboard_delete(text);
  CHECK(!strcmp(text, "하"));
  keyboard_delete(text);
  CHECK(!*text);
  storage_set_user("test-account-a");
  if (!storage_favorite("a001"))
    storage_toggle_favorite("a001");
  storage_history("a001", "a001-s01-e01", 3, 8);
  storage_set_user("test-account-b");
  CHECK(!storage_favorite("a001"));
  storage_set_user("test-account-a");
  CHECK(storage_favorite("a001"));
  CHECK(storage_resume("a001-s01-e01") == 3);
  storage_clear_history("a001");
  CHECK(storage_resume("a001-s01-e01") == 0);
  storage_set_user("");
  printf("ANIMORI_SELFTEST checks=%d failures=%d\n", checks, failures);
  return failures;
}
