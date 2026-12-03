#pragma once
#include <stdint.h>

// Một nốt âm thanh: tần số Hz và thời lượng mili giây.
// Đặt kiểu trong header để Arduino tạo prototype đúng thứ tự.
struct SoundNote { uint16_t hz, ms; };
