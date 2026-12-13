#ifndef ANIMORI_APP_H
#define ANIMORI_APP_H

#include <stdint.h>

struct Settings {
  uint32_t magic;
  uint32_t version;
  char base_url[256]; /* External HTTP forward proxy, e.g. http://192.168.1.20:8888 */
  int wifi_profile;
  int analog_deadzone;
  int repeat_delay;
  int repeat_rate;
  int transition_frames;
};

extern struct Settings settings;
void storage_init(void);
int storage_save_settings(void);

#endif
