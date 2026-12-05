/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/.
 */
#include "cubeb-internal.h"
#include "cubeb/cubeb.h"
#include "cubeb_tracing.h"

#include <audio/audio_manager_routing.h>
#include <dlfcn.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/asoundlib.h>
#include <unistd.h>

#define QNX_PREFER_RATE 48000
#define QNX_MIN_LATENCY_MS 40
#define QNX_MAX_CHANNELS 2
#define QNX_MIN_RATE 8000
#define QNX_MAX_RATE 48000

struct qnx_audio_syms {
  void * asound_dl;
  void * audioman_dl;
  int (*am_open_name)(audio_manager_audio_type_t, snd_pcm_t **, unsigned int *,
                      char *, int);
  int (*am_free_handle)(unsigned int);
  int (*pcm_open_preferred)(snd_pcm_t **, int *, int *, int);
  int (*pcm_close)(snd_pcm_t *);
  int (*pcm_set_disable)(snd_pcm_t *, int);
  int (*pcm_params)(snd_pcm_t *, snd_pcm_channel_params_t *);
  int (*pcm_prepare)(snd_pcm_t *, int);
  int (*pcm_setup)(snd_pcm_t *, snd_pcm_channel_setup_t *);
  int (*pcm_status)(snd_pcm_t *, snd_pcm_channel_status_t *);
  int (*pcm_flush)(snd_pcm_t *, int);
  int (*pcm_drain)(snd_pcm_t *);
  ssize_t (*pcm_write)(snd_pcm_t *, const void *, size_t);
};

struct cubeb {
  struct cubeb_ops const * ops;
  struct qnx_audio_syms syms;
};

struct cubeb_stream {
  struct cubeb * context;
  snd_pcm_t * pcm;
  unsigned int am_handle;
  pthread_t thread;
  int thread_created;
  pthread_mutex_t mutex;
  int running;
  int floating;
  unsigned int channels;
  unsigned int rate;
  unsigned int frag_frames;
  unsigned int frag_bytes;
  unsigned int frags;
  unsigned int out_frame_size;
  float volume;
  uint64_t frames_written;
  void * cb_buf;
  int16_t * pcm_buf;
  cubeb_data_callback data_cb;
  cubeb_state_callback state_cb;
  void * user_ptr;
};

static struct cubeb_ops const qnx_ops;

static int
qnx_load_syms(struct qnx_audio_syms * s)
{
  memset(s, 0, sizeof(*s));
  s->asound_dl = dlopen("libasound.so.2", RTLD_LAZY);
  if (!s->asound_dl) {
    s->asound_dl = dlopen("libasound.so", RTLD_LAZY);
  }
  if (!s->asound_dl) {
    return -1;
  }

  s->pcm_open_preferred = dlsym(s->asound_dl, "snd_pcm_open_preferred");
  s->pcm_close = dlsym(s->asound_dl, "snd_pcm_close");
  s->pcm_set_disable = dlsym(s->asound_dl, "snd_pcm_plugin_set_disable");
  s->pcm_params = dlsym(s->asound_dl, "snd_pcm_plugin_params");
  s->pcm_prepare = dlsym(s->asound_dl, "snd_pcm_plugin_prepare");
  s->pcm_setup = dlsym(s->asound_dl, "snd_pcm_plugin_setup");
  s->pcm_status = dlsym(s->asound_dl, "snd_pcm_plugin_status");
  s->pcm_flush = dlsym(s->asound_dl, "snd_pcm_plugin_flush");
  s->pcm_drain = dlsym(s->asound_dl, "snd_pcm_plugin_playback_drain");
  s->pcm_write = dlsym(s->asound_dl, "snd_pcm_plugin_write");

  if (!s->pcm_open_preferred || !s->pcm_close || !s->pcm_set_disable ||
      !s->pcm_params || !s->pcm_prepare || !s->pcm_setup || !s->pcm_status ||
      !s->pcm_flush || !s->pcm_write) {
    dlclose(s->asound_dl);
    s->asound_dl = NULL;
    return -1;
  }

  s->audioman_dl = dlopen("libaudio_manager.so.1", RTLD_LAZY);
  if (!s->audioman_dl) {
    s->audioman_dl = dlopen("libaudio_manager.so", RTLD_LAZY);
  }
  if (s->audioman_dl) {
    s->am_open_name = dlsym(s->audioman_dl, "audio_manager_snd_pcm_open_name");
    s->am_free_handle = dlsym(s->audioman_dl, "audio_manager_free_handle");
  }
  return 0;
}

static void
qnx_unload_syms(struct qnx_audio_syms * s)
{
  if (s->audioman_dl) {
    dlclose(s->audioman_dl);
    s->audioman_dl = NULL;
  }
  if (s->asound_dl) {
    dlclose(s->asound_dl);
    s->asound_dl = NULL;
  }
}

int
qnx_init(cubeb ** context, char const * context_name)
{
  cubeb * ctx;

  (void)context_name;
  ctx = calloc(1, sizeof(cubeb));
  if (!ctx) {
    return CUBEB_ERROR;
  }
  if (qnx_load_syms(&ctx->syms) != 0) {
    free(ctx);
    return CUBEB_ERROR;
  }
  ctx->ops = &qnx_ops;
  *context = ctx;
  return CUBEB_OK;
}

static void
qnx_destroy(cubeb * context)
{
  if (!context) {
    return;
  }
  qnx_unload_syms(&context->syms);
  free(context);
}

static char const *
qnx_get_backend_id(cubeb * context)
{
  (void)context;
  return "qnx";
}

static int
qnx_get_max_channel_count(cubeb * context, uint32_t * max_channels)
{
  (void)context;
  *max_channels = QNX_MAX_CHANNELS;
  return CUBEB_OK;
}

static int
qnx_get_min_latency(cubeb * context, cubeb_stream_params params,
                    uint32_t * latency_frames)
{
  (void)context;
  *latency_frames = (QNX_MIN_LATENCY_MS * params.rate) / 1000;
  return CUBEB_OK;
}

static int
qnx_get_preferred_sample_rate(cubeb * context, uint32_t * rate)
{
  (void)context;
  *rate = QNX_PREFER_RATE;
  return CUBEB_OK;
}

static void
qnx_convert_float_to_s16(int16_t * dst, const float * src, size_t samples,
                         float vol)
{
  size_t i;
  for (i = 0; i < samples; ++i) {
    float v = src[i] * vol;
    if (v >= 1.0f) {
      dst[i] = 32767;
    } else if (v <= -1.0f) {
      dst[i] = -32768;
    } else {
      dst[i] = (int16_t)(v * 32767.0f);
    }
  }
}

static void
qnx_scale_s16(int16_t * dst, const int16_t * src, size_t samples, float vol)
{
  size_t i;
  if (vol >= 0.999f) {
    if (dst != src) {
      memcpy(dst, src, samples * sizeof(int16_t));
    }
    return;
  }
  int32_t mul = (int32_t)(vol * 32768.0f);
  if (mul < 0) {
    mul = 0;
  }
  for (i = 0; i < samples; ++i) {
    dst[i] = (int16_t)(((int32_t)src[i] * mul) >> 15);
  }
}

static void *
qnx_io_thread(void * arg)
{
  cubeb_stream * s = (cubeb_stream *)arg;
  struct qnx_audio_syms * syms = &s->context->syms;
  cubeb_state final_state = CUBEB_STATE_STOPPED;
  int err_retries = 0;

  CUBEB_REGISTER_THREAD("cubeb rendering thread");
  s->state_cb(s, s->user_ptr, CUBEB_STATE_STARTED);

  while (1) {
    long got_frames;
    float vol;
    int running;

    pthread_mutex_lock(&s->mutex);
    running = s->running;
    vol = s->volume;
    pthread_mutex_unlock(&s->mutex);

    if (!running) {
      final_state = CUBEB_STATE_STOPPED;
      break;
    }

    got_frames = s->data_cb(s, s->user_ptr, NULL, s->cb_buf, s->frag_frames);
    if (got_frames == CUBEB_ERROR) {
      final_state = CUBEB_STATE_ERROR;
      break;
    }
    if (got_frames < 0) {
      final_state = CUBEB_STATE_ERROR;
      break;
    }

    if (got_frames > 0) {
      size_t sample_count = (size_t)got_frames * s->channels;
      if (s->floating) {
        qnx_convert_float_to_s16(s->pcm_buf, (const float *)s->cb_buf,
                                 sample_count, vol);
      } else {
        qnx_scale_s16(s->pcm_buf, (const int16_t *)s->cb_buf, sample_count,
                      vol);
      }

      size_t bytes_total = (size_t)got_frames * s->out_frame_size;
      size_t offset = 0;
      while (offset < bytes_total) {
        pthread_mutex_lock(&s->mutex);
        running = s->running;
        pthread_mutex_unlock(&s->mutex);
        if (!running) {
          final_state = CUBEB_STATE_STOPPED;
          goto done;
        }

        ssize_t w = syms->pcm_write(s->pcm, (uint8_t *)s->pcm_buf + offset,
                                    bytes_total - offset);
        if (w > 0) {
          offset += (size_t)w;
          err_retries = 0;
          pthread_mutex_lock(&s->mutex);
          s->frames_written += (uint64_t)w / s->out_frame_size;
          pthread_mutex_unlock(&s->mutex);
          continue;
        }

        snd_pcm_channel_status_t st;
        memset(&st, 0, sizeof(st));
        st.channel = SND_PCM_CHANNEL_PLAYBACK;
        if (syms->pcm_status(s->pcm, &st) == 0 &&
            (st.status == SND_PCM_STATUS_UNDERRUN ||
             st.status == SND_PCM_STATUS_READY ||
             st.status == SND_PCM_STATUS_ERROR)) {
          if (syms->pcm_prepare(s->pcm, SND_PCM_CHANNEL_PLAYBACK) == 0 &&
              err_retries < 8) {
            err_retries++;
            continue;
          }
        }
        if (w < 0 && errno == EINTR) {
          continue;
        }
        final_state = CUBEB_STATE_ERROR;
        goto done;
      }
    }

    if ((unsigned int)got_frames < s->frag_frames) {
      if (syms->pcm_drain) {
        syms->pcm_drain(s->pcm);
      } else {
        syms->pcm_flush(s->pcm, SND_PCM_CHANNEL_PLAYBACK);
      }
      final_state = CUBEB_STATE_DRAINED;
      break;
    }
  }

done:
  pthread_mutex_lock(&s->mutex);
  s->running = 0;
  pthread_mutex_unlock(&s->mutex);
  s->state_cb(s, s->user_ptr, final_state);
  CUBEB_UNREGISTER_THREAD();
  return NULL;
}

static void qnx_stream_destroy(cubeb_stream * stream);

static int
qnx_stream_init(cubeb * context, cubeb_stream ** stream,
                char const * stream_name, cubeb_devid input_device,
                cubeb_stream_params * input_stream_params,
                cubeb_devid output_device,
                cubeb_stream_params * output_stream_params,
                unsigned int latency_frames, cubeb_data_callback data_callback,
                cubeb_state_callback state_callback, void * user_ptr)
{
  struct qnx_audio_syms * syms = &context->syms;
  cubeb_stream * s;
  snd_pcm_channel_params_t pp;
  snd_pcm_channel_setup_t su;
  int rc;
  unsigned int req_frag_frames;

  (void)stream_name;
  (void)input_device;
  (void)output_device;

  if (input_stream_params != NULL) {
    return CUBEB_ERROR_NOT_SUPPORTED;
  }
  if (!output_stream_params ||
      (output_stream_params->prefs & CUBEB_STREAM_PREF_LOOPBACK)) {
    return CUBEB_ERROR_NOT_SUPPORTED;
  }
  if (output_stream_params->channels < 1 ||
      output_stream_params->channels > QNX_MAX_CHANNELS) {
    return CUBEB_ERROR_INVALID_FORMAT;
  }
  if (output_stream_params->rate < QNX_MIN_RATE ||
      output_stream_params->rate > QNX_MAX_RATE) {
    return CUBEB_ERROR_INVALID_FORMAT;
  }
  if (output_stream_params->format != CUBEB_SAMPLE_S16NE &&
      output_stream_params->format != CUBEB_SAMPLE_FLOAT32NE) {
    return CUBEB_ERROR_INVALID_FORMAT;
  }

  s = calloc(1, sizeof(cubeb_stream));
  if (!s) {
    return CUBEB_ERROR;
  }
  s->context = context;
  s->volume = 1.0f;
  s->data_cb = data_callback;
  s->state_cb = state_callback;
  s->user_ptr = user_ptr;
  s->floating = (output_stream_params->format == CUBEB_SAMPLE_FLOAT32NE);
  s->channels = output_stream_params->channels;
  s->rate = output_stream_params->rate;
  s->out_frame_size = s->channels * (unsigned int)sizeof(int16_t);

  if (pthread_mutex_init(&s->mutex, NULL) != 0) {
    free(s);
    return CUBEB_ERROR;
  }

  rc = -1;
  if (syms->am_open_name) {
    rc = syms->am_open_name(AUDIO_TYPE_MULTIMEDIA, &s->pcm, &s->am_handle,
                            "default", SND_PCM_OPEN_PLAYBACK);
  }
  if (rc < 0) {
    int card = -1, dev = 0;
    s->am_handle = 0;
    rc = syms->pcm_open_preferred(&s->pcm, &card, &dev, SND_PCM_OPEN_PLAYBACK);
  }
  if (rc < 0 || !s->pcm) {
    qnx_stream_destroy(s);
    return CUBEB_ERROR_DEVICE_UNAVAILABLE;
  }

  syms->pcm_set_disable(s->pcm, PLUGIN_MMAP);

  req_frag_frames = latency_frames > 0 ? (latency_frames / 2U) : 1024U;
  if (req_frag_frames < 512U) {
    req_frag_frames = 512U;
  }
  if (req_frag_frames > 2048U) {
    req_frag_frames = 2048U;
  }

  memset(&pp, 0, sizeof(pp));
  pp.mode = SND_PCM_MODE_BLOCK;
  pp.channel = SND_PCM_CHANNEL_PLAYBACK;
  pp.start_mode = SND_PCM_START_FULL;
  pp.stop_mode = SND_PCM_STOP_STOP;
  pp.buf.block.frag_size = (int)(req_frag_frames * s->out_frame_size);
  pp.buf.block.frags_min = 1;
  pp.buf.block.frags_max = 4;
  pp.format.interleave = 1;
  pp.format.rate = (int)s->rate;
  pp.format.voices = (int)s->channels;
  pp.format.format = SND_PCM_SFMT_S16_LE;

  if (syms->pcm_params(s->pcm, &pp) < 0 ||
      syms->pcm_prepare(s->pcm, SND_PCM_CHANNEL_PLAYBACK) < 0) {
    qnx_stream_destroy(s);
    return CUBEB_ERROR_INVALID_FORMAT;
  }

  memset(&su, 0, sizeof(su));
  su.channel = SND_PCM_CHANNEL_PLAYBACK;
  if (syms->pcm_setup(s->pcm, &su) < 0 || su.buf.block.frag_size <= 0) {
    qnx_stream_destroy(s);
    return CUBEB_ERROR;
  }

  s->frag_bytes = (unsigned int)su.buf.block.frag_size;
  s->frags = su.buf.block.frags > 0 ? (unsigned int)su.buf.block.frags : 2U;
  s->frag_frames = s->frag_bytes / s->out_frame_size;
  if (s->frag_frames == 0) {
    qnx_stream_destroy(s);
    return CUBEB_ERROR;
  }

  size_t cb_frame_size =
      s->channels * (s->floating ? sizeof(float) : sizeof(int16_t));
  s->cb_buf = calloc(s->frag_frames, cb_frame_size);
  s->pcm_buf = (int16_t *)calloc(s->frag_frames, s->out_frame_size);
  if (!s->cb_buf || !s->pcm_buf) {
    qnx_stream_destroy(s);
    return CUBEB_ERROR;
  }

  *stream = s;
  return CUBEB_OK;
}

static int
qnx_stream_start(cubeb_stream * stream)
{
  struct qnx_audio_syms * syms = &stream->context->syms;
  pthread_mutex_lock(&stream->mutex);
  if (stream->running) {
    pthread_mutex_unlock(&stream->mutex);
    return CUBEB_OK;
  }
  pthread_mutex_unlock(&stream->mutex);

  if (stream->thread_created) {
    pthread_join(stream->thread, NULL);
    stream->thread_created = 0;
  }

  syms->pcm_prepare(stream->pcm, SND_PCM_CHANNEL_PLAYBACK);

  pthread_mutex_lock(&stream->mutex);
  stream->running = 1;
  pthread_mutex_unlock(&stream->mutex);

  if (pthread_create(&stream->thread, NULL, qnx_io_thread, stream) != 0) {
    pthread_mutex_lock(&stream->mutex);
    stream->running = 0;
    pthread_mutex_unlock(&stream->mutex);
    return CUBEB_ERROR;
  }
  stream->thread_created = 1;
  return CUBEB_OK;
}

static int
qnx_stream_stop(cubeb_stream * stream)
{
  struct qnx_audio_syms * syms = &stream->context->syms;
  pthread_mutex_lock(&stream->mutex);
  stream->running = 0;
  pthread_mutex_unlock(&stream->mutex);

  if (stream->thread_created) {
    pthread_join(stream->thread, NULL);
    stream->thread_created = 0;
  }
  if (stream->pcm) {
    syms->pcm_flush(stream->pcm, SND_PCM_CHANNEL_PLAYBACK);
  }
  return CUBEB_OK;
}

static void
qnx_stream_destroy(cubeb_stream * stream)
{
  if (!stream) {
    return;
  }
  struct qnx_audio_syms * syms = &stream->context->syms;
  qnx_stream_stop(stream);
  if (stream->pcm) {
    syms->pcm_close(stream->pcm);
    stream->pcm = NULL;
  }
  if (stream->am_handle && syms->am_free_handle) {
    syms->am_free_handle(stream->am_handle);
    stream->am_handle = 0;
  }
  pthread_mutex_destroy(&stream->mutex);
  free(stream->cb_buf);
  free(stream->pcm_buf);
  free(stream);
}

static int
qnx_stream_get_position(cubeb_stream * stream, uint64_t * position)
{
  pthread_mutex_lock(&stream->mutex);
  *position = stream->frames_written;
  pthread_mutex_unlock(&stream->mutex);
  return CUBEB_OK;
}

static int
qnx_stream_get_latency(cubeb_stream * stream, uint32_t * latency)
{
  struct qnx_audio_syms * syms = &stream->context->syms;
  snd_pcm_channel_status_t st;
  memset(&st, 0, sizeof(st));
  st.channel = SND_PCM_CHANNEL_PLAYBACK;
  if (syms->pcm_status(stream->pcm, &st) == 0 && st.count > 0 &&
      stream->out_frame_size > 0) {
    uint32_t total_buf_frames = (stream->frag_bytes * stream->frags) /
                                stream->out_frame_size;
    uint32_t queued_frames = (uint32_t)st.count / stream->out_frame_size;
    *latency = queued_frames <= total_buf_frames ? queued_frames
                                                 : total_buf_frames;
    return CUBEB_OK;
  }
  *latency = stream->frag_frames * stream->frags;
  return CUBEB_OK;
}

static int
qnx_stream_set_volume(cubeb_stream * stream, float volume)
{
  pthread_mutex_lock(&stream->mutex);
  stream->volume = volume < 0.0f ? 0.0f : (volume > 1.0f ? 1.0f : volume);
  pthread_mutex_unlock(&stream->mutex);
  return CUBEB_OK;
}

static int
qnx_stream_set_name(cubeb_stream * stream, char const * stream_name)
{
  (void)stream;
  (void)stream_name;
  return CUBEB_OK;
}

static int
qnx_enumerate_devices(cubeb * context, cubeb_device_type type,
                      cubeb_device_collection * collection)
{
  (void)context;
  collection->count = 0;
  collection->device = NULL;
  if (type & CUBEB_DEVICE_TYPE_OUTPUT) {
    collection->device = calloc(1, sizeof(cubeb_device_info));
    if (!collection->device) {
      return CUBEB_ERROR;
    }
    collection->device[0].devid = (cubeb_devid)(uintptr_t)1;
    collection->device[0].device_id = strdup("default");
    collection->device[0].friendly_name = strdup("QNX Audio Output");
    collection->device[0].group_id = strdup("qnx");
    collection->device[0].vendor_name = strdup("BlackBerry 10");
    collection->device[0].type = CUBEB_DEVICE_TYPE_OUTPUT;
    collection->device[0].state = CUBEB_DEVICE_STATE_ENABLED;
    collection->device[0].preferred = CUBEB_DEVICE_PREF_ALL;
    collection->device[0].format = CUBEB_DEVICE_FMT_S16NE | CUBEB_DEVICE_FMT_F32NE;
    collection->device[0].default_format = CUBEB_DEVICE_FMT_S16NE;
    collection->device[0].max_channels = QNX_MAX_CHANNELS;
    collection->device[0].default_rate = QNX_PREFER_RATE;
    collection->device[0].min_rate = QNX_MIN_RATE;
    collection->device[0].max_rate = QNX_MAX_RATE;
    collection->device[0].latency_lo = 1024;
    collection->device[0].latency_hi = 4096;
    collection->count = 1;
  }
  return CUBEB_OK;
}

static int
qnx_device_collection_destroy(cubeb * context,
                              cubeb_device_collection * collection)
{
  size_t i;
  (void)context;
  for (i = 0; i < collection->count; ++i) {
    free((void *)collection->device[i].device_id);
    free((void *)collection->device[i].friendly_name);
    free((void *)collection->device[i].group_id);
    free((void *)collection->device[i].vendor_name);
  }
  free(collection->device);
  collection->device = NULL;
  collection->count = 0;
  return CUBEB_OK;
}

static struct cubeb_ops const qnx_ops = {
    .init = qnx_init,
    .get_backend_id = qnx_get_backend_id,
    .get_max_channel_count = qnx_get_max_channel_count,
    .get_min_latency = qnx_get_min_latency,
    .get_preferred_sample_rate = qnx_get_preferred_sample_rate,
    .get_supported_input_processing_params = NULL,
    .enumerate_devices = qnx_enumerate_devices,
    .device_collection_destroy = qnx_device_collection_destroy,
    .destroy = qnx_destroy,
    .stream_init = qnx_stream_init,
    .stream_destroy = qnx_stream_destroy,
    .stream_start = qnx_stream_start,
    .stream_stop = qnx_stream_stop,
    .stream_get_position = qnx_stream_get_position,
    .stream_get_latency = qnx_stream_get_latency,
    .stream_get_input_latency = NULL,
    .stream_set_volume = qnx_stream_set_volume,
    .stream_set_name = qnx_stream_set_name,
    .stream_get_current_device = NULL,
    .stream_set_input_mute = NULL,
    .stream_set_input_processing_params = NULL,
    .stream_device_destroy = NULL,
    .stream_register_device_changed_callback = NULL,
    .register_device_collection_changed = NULL};
