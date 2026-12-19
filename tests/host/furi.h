#pragma once
#include <stdio.h>
#include <string.h>
#define FURI_LOG_E(tag, ...) fprintf(stderr, __VA_ARGS__)
size_t strlcpy(char* d, const char* s, size_t n);
