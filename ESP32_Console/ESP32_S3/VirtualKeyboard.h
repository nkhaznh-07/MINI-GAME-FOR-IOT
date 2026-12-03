#ifndef VIRTUAL_KEYBOARD_H
#define VIRTUAL_KEYBOARD_H

#include <Arduino.h>

// Chế độ bộ ký tự bàn phím ảo.
enum KeyMode {
    MODE_LOWERCASE,
    MODE_UPPERCASE,
    MODE_NUMBERS,
    MODE_SYMBOLS
};

// Loại hành động của phím.
enum KeyType {
    KEY_CHAR,
    KEY_SHIFT,
    KEY_BACKSPACE,
    KEY_MODE_NUM,
    KEY_MODE_SYM,
    KEY_MODE_ABC,
    KEY_SPACE,
    KEY_ENTER
};

// Hình học phím (pixel), nhãn theo chế độ và hành động.
struct Key {
    int x, y, w, h;
    const char* labelLower;
    const char* labelUpper;
    const char* labelNum;
    const char* labelSym;
    KeyType type;
};

class VirtualKeyboard {
private:
    KeyMode currentMode; // Bộ ký tự hiện hành.
    int screenWidth; // Chiều rộng TFT (pixel).
    int screenHeight; // Chiều cao TFT (pixel).
    int kbY; // Tọa độ bắt đầu vùng bàn phím.
    int kbHeight; // Chiều cao vùng bàn phím.

    // Con trỏ hàng/cột dùng nút điều hướng vật lý.
    int cursorRow;
    int cursorCol;

    // Callback do firmware cung cấp để tách logic phím khỏi thư viện vẽ.
    void (*drawKeyCallback)(int x, int y, int w, int h, const char* label, bool isSpecial, bool isPressed);

public:
    VirtualKeyboard();

    void begin(int width, int height, int startY,
               void (*drawFunc)(int x, int y, int w, int h, const char* label, bool isSpecial, bool isPressed));

    void draw();
    // Trả chế độ ký tự hiện tại.
    KeyMode getMode() { return currentMode; }
    void setMode(KeyMode mode);
    String handleTouch(int touchX, int touchY);

    // Điều hướng bằng nút vật lý; giữ API cảm ứng dự phòng.
    void resetCursor();
    void moveCursor(int dx, int dy);
    String pressSelectedKey();
};

#endif