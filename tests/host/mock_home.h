#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <storage/storage.h>

typedef void FuriString, FuriPubSub, FuriMutex, FuriMessageQueue, ViewPort, Gui, Canvas;
typedef unsigned InputKey, DateTime;
typedef struct {unsigned frames, rate;} Icon;
typedef Icon IconAnimation;
#define EXT_PATH(p) "/ext/" p
#define FURI_LOG_W(tag, ...) fprintf(stderr, __VA_ARGS__)
#define FSE_OK 0
#define furi_record_open(name) NULL
#define furi_record_close(name) ((void)0)
#define furi_mutex_acquire(m, t) ((void)0)
#define furi_mutex_release(m) ((void)0)
#define icon_get_frame_count(i) ((i)->frames)
IconAnimation* icon_animation_alloc(const Icon*);
void icon_animation_start(IconAnimation*);
void icon_animation_stop(IconAnimation*);
void icon_animation_free(IconAnimation*);
int storage_sd_status(Storage*);
bool storage_file_exists(Storage*, const char*);
