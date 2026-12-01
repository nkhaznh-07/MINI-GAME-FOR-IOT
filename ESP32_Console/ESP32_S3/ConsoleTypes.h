#pragma once
#include <stdint.h>

struct SoundNote { uint16_t hz, ms; };
enum ContentMode { CONTENT_CURR_SLIDE, CONTENT_TEXT, CONTENT_NEXT_SLIDE };
