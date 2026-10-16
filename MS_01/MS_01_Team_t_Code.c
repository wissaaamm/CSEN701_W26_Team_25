#include "pico/stdlib.h"

#define BTN_ON  17
#define BTN_OFF 16
#define LED_PIN 15

int main(void)
{
    gpio_init(BTN_ON);
    gpio_set_dir(BTN_ON, GPIO_IN);
    gpio_pull_down(BTN_ON);

    gpio_init(BTN_OFF);
    gpio_set_dir(BTN_OFF, GPIO_IN);
    gpio_pull_up(BTN_OFF);

    gpio_init(LED_PIN);
    gpio_put(LED_PIN, 0);
    gpio_set_dir(LED_PIN, GPIO_OUT);

    while (true) {
        if (gpio_get(BTN_OFF) == 0) {
            gpio_put(LED_PIN, 0);
        } else if (gpio_get(BTN_ON) == 1) {
            gpio_put(LED_PIN, 1);
        }
    }
}