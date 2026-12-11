/* AMV1 is independent baseline JPEG frames plus little-endian stereo PCM.
 * No MPEG/H.264 decoder or kernel-mode audio import is used here. */
#include "player.h"
#include "render.h"
#include <pspiofilemgr.h>

#include <jerror.h>
#include <stddef.h>
#include <stdio.h>
#include <jpeglib.h>
#include <limits.h>
#include <malloc.h>
#include <pspaudio.h>
#include <pspctrl.h>
#include <pspthreadman.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AMV_HEADER_BYTES 32u
#define AMV_JPEG_MAX (128u * 1024u)
#define AMV_FRAMES_MAX 18000u
#define AMV_WIDTH_MAX 480u
#define AMV_HEIGHT_MAX 272u
#define AMV_SAMPLES_MAX 4096u
#define PLAYER_VOLUME (PSP_AUDIO_VOLUME_MAX / 8)

/* PSPSDK's strong sceAudioSetFrequency import is kernel-only. A user-mode
 * integration may supply a safe shim; otherwise normal channels default to
 * 44100 Hz. Never link libpspaudio_driver into this user-mode application. */
extern int sceAudioSetFrequency(int frequency) __attribute__((weak));

typedef struct {
  uint32_t width, height, fps, count, rate, channels, samples;
} AmvHeader;

typedef struct {
  struct jpeg_error_mgr base;
  jmp_buf jump;
} JpegError;

typedef struct {
  struct jpeg_decompress_struct jpeg;
  JpegError error;
  struct jpeg_source_mgr source;
  unsigned char row[AMV_WIDTH_MAX * 3u];
} JpegDecoder;

static uint32_t le32(const unsigned char *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int read_exact(FILE *file, void *buffer, size_t bytes) {
  return fread(buffer, 1, bytes, file) == bytes;
}

static const char *read_header(FILE *file, AmvHeader *h, uint32_t *file_size) {
  unsigned char bytes[AMV_HEADER_BYTES];
  long length;
  uint64_t minimum;
  if (fseek(file, 0, SEEK_END) != 0 || (length = ftell(file)) < 0 ||
      (uint64_t)length > 0x7fffffffu || fseek(file, 0, SEEK_SET) != 0)
    return "File too large or not seekable";
  if (!read_exact(file, bytes, sizeof(bytes)))
    return "Truncated AMV1 header";
  if (memcmp(bytes, "AMV1", 4) != 0)
    return "Not an AMV1 video";
  h->width = le32(bytes + 4);
  h->height = le32(bytes + 8);
  h->fps = le32(bytes + 12);
  h->count = le32(bytes + 16);
  h->rate = le32(bytes + 20);
  h->channels = le32(bytes + 24);
  h->samples = le32(bytes + 28);
  if (!h->width || h->width > AMV_WIDTH_MAX || !h->height || h->height > AMV_HEIGHT_MAX)
    return "Dimensions must fit 480 x 272";
  if (!h->fps || h->fps > 60u)
    return "Invalid frame rate (1 to 60)";
  if (!h->count || h->count > AMV_FRAMES_MAX)
    return "Invalid frame count";
  if (h->rate != 44100u || h->channels != 2u)
    return "Audio must be 44100 Hz stereo";
  if (!h->samples || h->samples > AMV_SAMPLES_MAX || (h->samples & 63u))
    return "Invalid audio block length";
  /* Do not allocate anything based on an unvalidated header or length. */
  minimum = AMV_HEADER_BYTES + (uint64_t)h->count * (8u + 4u + h->samples * 4u);
  if (minimum > (uint64_t)length)
    return "Truncated AMV1 records";
  *file_size = (uint32_t)length;
  return NULL;
}

/* The first pass validates every record with no heap allocations. The second
 * bounded pass stores offsets, never a complete compressed/decompressed file.
 */
static const char *scan_records(FILE *file, const AmvHeader *h, uint32_t length,
                                uint32_t *offsets) {
  uint32_t offset = AMV_HEADER_BYTES, i;
  unsigned char sizes[8];
  for (i = 0; i < h->count; ++i) {
    uint32_t jpg, pcm, remaining;
    if (offset > length || length - offset < sizeof(sizes))
      return "Truncated record header";
    if (fseek(file, (long)offset, SEEK_SET) != 0 || !read_exact(file, sizes, sizeof(sizes)))
      return "Cannot read record";
    jpg = le32(sizes);
    pcm = le32(sizes + 4);
    if (jpg < 4u || jpg > AMV_JPEG_MAX)
      return "JPEG exceeds 128 KiB limit";
    if (pcm != h->samples * 4u)
      return "Incorrect PCM block size";
    remaining = length - offset - 8u;
    /* Subtract before adding: even 0xffffffff lengths cannot wrap. */
    if (jpg > remaining || pcm > remaining - jpg)
      return "Truncated JPEG or PCM data";
    if (offsets)
      offsets[i] = offset;
    offset += 8u + jpg + pcm;
  }
  if (offset != length)
    return "Unexpected trailing file data";
  return NULL;
}

static void jpeg_failure(j_common_ptr common) {
  JpegError *error = (JpegError *)common->err;
  longjmp(error->jump, 1);
}

static void jpeg_message(j_common_ptr common, int level) {
  /* Treat corrupt/truncated JPEG warnings as errors, not invented pixels. */
  if (level < 0)
    jpeg_failure(common);
}

static void source_noop(j_decompress_ptr jpeg) { (void)jpeg; }

static boolean source_exhausted(j_decompress_ptr jpeg) {
  ERREXIT(jpeg, JERR_INPUT_EOF);
  return FALSE;
}

static void source_skip(j_decompress_ptr jpeg, long bytes) {
  if (bytes <= 0)
    return;
  if ((unsigned long)bytes > jpeg->src->bytes_in_buffer)
    ERREXIT(jpeg, JERR_INPUT_EOF);
  jpeg->src->next_input_byte += bytes;
  jpeg->src->bytes_in_buffer -= (size_t)bytes;
}

static int decode_jpeg(JpegDecoder *d, const unsigned char *data, uint32_t size, const AmvHeader *h,
                       uint32_t *pixels) {
  uint32_t y;
  if (size < 4u || data[0] != 0xff || data[1] != 0xd8 || data[size - 2u] != 0xff ||
      data[size - 1u] != 0xd9)
    return -1;
  /* The mutable decoder lives on the heap: its state remains defined after
   * longjmp, unlike non-volatile automatic objects changed after setjmp. */
  memset(&d->jpeg, 0, sizeof(d->jpeg));
  d->jpeg.err = jpeg_std_error(&d->error.base);
  d->error.base.error_exit = jpeg_failure;
  d->error.base.emit_message = jpeg_message;
  if (setjmp(d->error.jump)) {
    if (d->jpeg.mem)
      jpeg_destroy_decompress(&d->jpeg);
    return -1;
  }
  jpeg_create_decompress(&d->jpeg);
  d->jpeg.mem->max_memory_to_use = 2L * 1024L * 1024L;
  memset(&d->source, 0, sizeof(d->source));
  d->source.next_input_byte = data;
  d->source.bytes_in_buffer = size;
  d->source.init_source = source_noop;
  d->source.fill_input_buffer = source_exhausted;
  d->source.skip_input_data = source_skip;
  d->source.resync_to_restart = jpeg_resync_to_restart;
  d->source.term_source = source_noop;
  d->jpeg.src = &d->source;
  if (jpeg_read_header(&d->jpeg, TRUE) != JPEG_HEADER_OK || d->jpeg.image_width != h->width ||
      d->jpeg.image_height != h->height || d->jpeg.data_precision != 8 ||
      d->jpeg.progressive_mode || d->jpeg.arith_code || jpeg_has_multiple_scans(&d->jpeg) ||
      (d->jpeg.num_components != 1 && d->jpeg.num_components != 3) ||
      (d->jpeg.jpeg_color_space != JCS_GRAYSCALE && d->jpeg.jpeg_color_space != JCS_YCbCr &&
       d->jpeg.jpeg_color_space != JCS_RGB)) {
    jpeg_destroy_decompress(&d->jpeg);
    return -1;
  }
  /* Bound MCU work as well as output pixels. Normal 4:2:0/4:2:2/4:4:4 fit. */
  for (y = 0; y < (uint32_t)d->jpeg.num_components; ++y) {
    if (d->jpeg.comp_info[y].h_samp_factor < 1 || d->jpeg.comp_info[y].h_samp_factor > 2 ||
        d->jpeg.comp_info[y].v_samp_factor < 1 || d->jpeg.comp_info[y].v_samp_factor > 2) {
      jpeg_destroy_decompress(&d->jpeg);
      return -1;
    }
  }
  d->jpeg.out_color_space = JCS_RGB;
  d->jpeg.do_fancy_upsampling = FALSE;
  d->jpeg.dct_method = JDCT_IFAST;
  if (!jpeg_start_decompress(&d->jpeg) || d->jpeg.output_width != h->width ||
      d->jpeg.output_height != h->height || d->jpeg.output_components != 3) {
    jpeg_destroy_decompress(&d->jpeg);
    return -1;
  }
  for (y = 0; y < h->height; ++y) {
    uint32_t x;
    JSAMPROW row = d->row;
    if (jpeg_read_scanlines(&d->jpeg, &row, 1) != 1)
      ERREXIT(&d->jpeg, JERR_INPUT_EOF);
    for (x = 0; x < h->width; ++x)
      pixels[y * h->width + x] = RGB(row[x * 3u], row[x * 3u + 1u], row[x * 3u + 2u]);
  }
  if (!jpeg_finish_decompress(&d->jpeg) || d->source.bytes_in_buffer != 0u) {
    jpeg_destroy_decompress(&d->jpeg);
    return -1;
  }
  jpeg_destroy_decompress(&d->jpeg);
  return 0;
}

static const char *load_frame(FILE *file, const AmvHeader *h, const uint32_t *index,
                              uint32_t length, uint32_t frame, unsigned char *jpg, void *pcm,
                              JpegDecoder *decoder, uint32_t *pixels) {
  unsigned char sizes[8];
  uint32_t jpg_size, pcm_size, end;
  if (frame >= h->count)
    return "Invalid playback position";
  if (fseek(file, (long)index[frame], SEEK_SET) != 0 || !read_exact(file, sizes, sizeof(sizes)))
    return "Cannot seek video";
  jpg_size = le32(sizes);
  pcm_size = le32(sizes + 4);
  end = frame + 1u < h->count ? index[frame + 1u] : length;
  if (jpg_size < 4u || jpg_size > AMV_JPEG_MAX || pcm_size != h->samples * 4u ||
      end < index[frame] || end - index[frame] < 8u ||
      (uint64_t)jpg_size + pcm_size != end - index[frame] - 8u)
    return "Video changed or record damaged";
  if (!read_exact(file, jpg, jpg_size) || !read_exact(file, pcm, pcm_size))
    return "Truncated frame data";
  if (decode_jpeg(decoder, jpg, jpg_size, h, pixels) < 0)
    return "Invalid or unsupported JPEG frame";
  return NULL;
}

static uint32_t buttons(void) {
  SceCtrlData pad;
  memset(&pad, 0, sizeof(pad));
  if (sceCtrlPeekBufferPositive(&pad, 1) <= 0)
    return 0;
  return pad.Buttons;
}

static void audio_drain(int channel) {
  uint64_t deadline = (uint64_t)sceKernelGetSystemTimeWide() + 200000u;
  /* Blocking output queues the current buffer; it is not safe to free it
   * until the final chunk has drained. A block is at most 93 ms. */
  while (channel >= 0 && sceAudioGetChannelRestLen(channel) > 0 &&
         (uint64_t)sceKernelGetSystemTimeWide() < deadline)
    sceKernelDelayThread(1000);
}

static void error_screen(const char *message) {
  uint32_t old = buttons();
  render_begin(RGB(0, 0, 0));
  render_text(20, 65, "AMV1 playback failed", COL_TEXT, 440);
  render_text(20, 100, message, COL_TEXT, 440);
  render_text(20, 160, "X or START: return", COL_MUTED, 440);
  render_end();
  for (;;) {
    uint32_t now = buttons(), pressed = now & ~old;
    old = now;
    if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_START))
      break;
    sceKernelDelayThread(10000);
  }
}

static void draw_frame(const AmvHeader *h, const uint32_t *pixels, int visible, int paused,
                       int audio, uint32_t frame) {
  char line[100];
  render_begin(RGB(0, 0, 0));
  if (visible)
    render_rgba((480 - (int)h->width) / 2, (272 - (int)h->height) / 2, (int)h->width,
                (int)h->height, pixels);
  /* Keep full-size video unobscured during playback; controls appear paused. */
  if (paused || audio < 0) {
    render_rect(0, 232, 480, 40, COL_BG);
    snprintf(line, sizeof(line), "%s  %lu / %lu s%s", paused ? "PAUSED" : "PLAY",
             (unsigned long)(frame / h->fps), (unsigned long)((h->count + h->fps - 1u) / h->fps),
             audio < 0 ? "  (silent timer mode)" : "");
    render_text(8, 234, line, COL_TEXT, 464);
    render_text(8, 251, "O: play/pause  X/START: exit  L/R: seek 5s", COL_MUTED, 464);
  }
  render_end();
}

int player_run(const char *path, int start_seconds, int *end_seconds) {
  FILE *file = NULL;
  AmvHeader h;
  JpegDecoder *decoder = NULL;
  uint32_t *index = NULL, *pixels = NULL;
  unsigned char *jpg = NULL, *pcm = NULL;
  uint32_t length = 0, frame = 0, old, loaded_frame = UINT32_MAX;
  uint32_t pcm_slot = 0;
  uint64_t deadline = 0, period = 0;
  int channel = -1, result = -1, paused = 0, visible = 0, preview = 1;
  int header_ok = 0;
  const char *error = NULL;
  if (end_seconds)
    *end_seconds = start_seconds > 0 ? start_seconds : 0;
  if (!path || !*path) {
    error = "Missing video path";
    goto cleanup;
  }
  file = fopen(path, "rb");
  if (!file) {
    error = "Cannot open downloaded video";
    goto cleanup;
  }
  error = read_header(file, &h, &length);
  if (error)
    goto cleanup;
  header_ok = 1;
  error = scan_records(file, &h, length, NULL);
  if (error)
    goto cleanup;
  {
    uint64_t requested = start_seconds > 0 ? (uint64_t)start_seconds * h.fps : 0;
    if (requested >= h.count) {
      frame = h.count;
      result = 0;
      goto cleanup;
    }
    frame = (uint32_t)requested;
  }
  index = malloc((size_t)h.count * sizeof(*index));
  pixels = memalign(64, (size_t)h.width * h.height * sizeof(*pixels));
  jpg = malloc(AMV_JPEG_MAX);
  pcm = memalign(64, (size_t)h.samples * 4u * 2u);
  decoder = calloc(1, sizeof(*decoder));
  if (!index || !pixels || !jpg || !pcm || !decoder) {
    error = "Not enough memory for playback";
    goto cleanup;
  }
  error = scan_records(file, &h, length, index);
  if (error)
    goto cleanup;
  /* A weak, optional safe shim avoids any kernel import in this module. */
  if (!sceAudioSetFrequency || sceAudioSetFrequency(44100) >= 0)
    channel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, (int)h.samples, PSP_AUDIO_FORMAT_STEREO);
  sceCtrlSetSamplingCycle(0);
  sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
  old = buttons(); /* Held menu buttons must be released before acting. */
  period = 1000000u / h.fps;
  deadline = (uint64_t)sceKernelGetSystemTimeWide();
  while (frame < h.count) {
    uint32_t now_buttons = buttons(), pressed = now_buttons & ~old;
    uint64_t now;
    old = now_buttons;
    if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_START)) {
      result = 1;
      break;
    }
    if (pressed & PSP_CTRL_CIRCLE) {
      paused = !paused;
      if (paused)
        audio_drain(channel);
      deadline = (uint64_t)sceKernelGetSystemTimeWide();
    }
    if (pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) {
      uint32_t step = h.fps * 5u;
      audio_drain(channel);
      if (pressed & PSP_CTRL_LEFT)
        frame = frame > step ? frame - step : 0;
      else
        frame = step < h.count - frame ? frame + step : h.count - 1u;
      loaded_frame = UINT32_MAX;
      preview = 1;
      deadline = (uint64_t)sceKernelGetSystemTimeWide();
    }
    now = (uint64_t)sceKernelGetSystemTimeWide();
    if (!paused && channel < 0 && now < deadline) {
      uint64_t delay = deadline - now;
      sceKernelDelayThread((unsigned int)(delay > 10000u ? 10000u : delay));
      continue;
    }
    if (!paused || preview) {
      if (loaded_frame != frame) {
        error = load_frame(file, &h, index, length, frame, jpg, pcm + pcm_slot * h.samples * 4u,
                           decoder, pixels);
        if (error)
          goto cleanup;
        loaded_frame = frame;
        visible = 1;
      }
      preview = 0;
    }
    if (paused) {
      draw_frame(&h, pixels, visible, paused, channel, frame);
      sceKernelDelayThread(10000);
      continue;
    }
    if (channel >= 0 &&
        sceAudioOutputBlocking(channel, PLAYER_VOLUME, pcm + pcm_slot * h.samples * 4u) < 0) {
      audio_drain(channel);
      sceAudioChRelease(channel);
      channel = -1;
      deadline = (uint64_t)sceKernelGetSystemTimeWide();
    }
    draw_frame(&h, pixels, visible, 0, channel, frame);
    if (frame == h.fps * 2u) {
      FILE *capture = fopen("capture_video.flag", "rb");
      if (capture) {
        fclose(capture);
        sceIoDevctl("emulator:", 0x20, NULL, 0, NULL, 0);
      }
    }
    ++frame;
    pcm_slot ^= 1u; /* Never overwrite an asynchronously playing buffer. */
    if (channel < 0) {
      now = (uint64_t)sceKernelGetSystemTimeWide();
      deadline += period;
      /* Decode/render time belongs inside the period, not after it.
       * If decoding overruns, avoid a burst of catch-up frames. */
      if (deadline < now)
        deadline = now;
    }
  }
  if (result != 1) {
    if (channel < 0) {
      uint64_t now = (uint64_t)sceKernelGetSystemTimeWide();
      if (deadline > now)
        sceKernelDelayThread((unsigned int)(deadline - now));
    }
    result = 0;
  }
cleanup:
  audio_drain(channel);
  if (channel >= 0)
    sceAudioChRelease(channel);
  if (file)
    fclose(file);
  if (decoder && decoder->jpeg.mem)
    jpeg_destroy_decompress(&decoder->jpeg);
  free(decoder);
  free(pcm);
  free(jpg);
  free(pixels);
  free(index);
  if (end_seconds && header_ok)
    *end_seconds = (int)(frame / h.fps);
  if (error) {
    error_screen(error);
    return -1;
  }
  return result;
}
