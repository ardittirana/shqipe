#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct Storage Storage;
typedef struct File File;
#define INT_PATH(x) "/int/" x
enum { FSAM_READ, FSAM_WRITE };
enum { FSOM_OPEN_EXISTING, FSOM_CREATE_ALWAYS };
File* storage_file_alloc(Storage* s);
bool storage_file_open(File* f, const char* path, int am, int om);
size_t storage_file_read(File* f, void* buf, size_t n);
size_t storage_file_write(File* f, const void* buf, size_t n);
bool storage_file_close(File* f);
void storage_file_free(File* f);
