#ifndef RGB_LED_H
#define RGB_LED_H

#include <cstdint>
#include "pins.h"

struct RgbColor {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

namespace rgb {
constexpr RgbColor OFF    {  0,   0,   0};
constexpr RgbColor RED    {255,   0,   0};
constexpr RgbColor GREEN  {  0, 255,   0};
constexpr RgbColor BLUE   {  0,   0, 255};
constexpr RgbColor YELLOW {255,  90,   0};
}

class RgbLed {
public:
    RgbLed(unsigned pin_r = PIN_RGB_R,
           unsigned pin_g = PIN_RGB_G,
           unsigned pin_b = PIN_RGB_B);

    void init();
    void set(RgbColor c);   // 0..255 per channel
    void off();

private:
    unsigned pins_[3];
};

#endif
