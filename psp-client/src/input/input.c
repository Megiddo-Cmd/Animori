#include "input.h"
#include "app.h"
#include <pspctrl.h>
#include <pspkernel.h>
static unsigned previous;
static unsigned long long next_repeat;
static unsigned repeating;
void input_reset(void) {
  previous = 0;
  repeating = 0;
  next_repeat = 0;
}
unsigned input_poll(void) {
  SceCtrlData p;
  sceCtrlPeekBufferPositive(&p, 1);
  unsigned held = p.Buttons;
  int d = settings.analog_deadzone;
  if (p.Lx < 128 - d)
    held |= PSP_CTRL_LEFT;
  if (p.Lx > 128 + d)
    held |= PSP_CTRL_RIGHT;
  if (p.Ly < 128 - d)
    held |= PSP_CTRL_UP;
  if (p.Ly > 128 + d)
    held |= PSP_CTRL_DOWN;
  unsigned edge = held & ~previous;
  unsigned dirs = held & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT | PSP_CTRL_UP | PSP_CTRL_DOWN);
  unsigned long long now = sceKernelGetSystemTimeWide();
  if (dirs != repeating) {
    repeating = dirs;
    next_repeat = now + (unsigned long long)settings.repeat_delay * 1000;
  } else if (dirs && now >= next_repeat) {
    edge |= dirs;
    next_repeat = now + (unsigned long long)settings.repeat_rate * 1000;
  }
  previous = held;
  return edge;
}
