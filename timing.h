#pragma once
#include <stdint.h>
#define CAPACITY 65536u
typedef struct { uint32_t us,rate,segment,frames; } Arrival;
void timing_break(void);
void timing_note(unsigned rate,unsigned frames);
int timing_save(const char *dir);
