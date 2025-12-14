#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "hardware/dma.h"

#define CAPTURE_CHANNEL 1          // ADC1 → GPIO 27
#define CAPTURE_DEPTH 50000        // 100kB total (2 bytes/sample)
#define TRIGGER_GPIO 0             // GPIO 0 → 1kHz square wave

static uint16_t capture_buf[CAPTURE_DEPTH];
volatile bool ready_for_next = true;

// === 1 kHz GPIO trigger ===
bool trigger_state = false;

bool trigger_callback(struct repeating_timer *t) {
    trigger_state = !trigger_state;
    gpio_put(TRIGGER_GPIO, trigger_state);
    return true;
}

// === ADC Sampling ===
void start_adc_capture() {
    adc_gpio_init(26 + CAPTURE_CHANNEL); // GPIO 27
    adc_init();
    adc_select_input(CAPTURE_CHANNEL);
    adc_fifo_setup(true, true, 1, false, true); // Enable FIFO, auto-shift
    adc_set_clkdiv(0);  // Max speed

    uint dma_chan = dma_claim_unused_channel(true);
    dma_channel_config cfg = dma_channel_get_default_config(dma_chan);
    channel_config_set_transfer_data_size(&cfg, DMA_SIZE_16);
    channel_config_set_read_increment(&cfg, false);
    channel_config_set_write_increment(&cfg, true);
    channel_config_set_dreq(&cfg, DREQ_ADC);

    dma_channel_configure(
        dma_chan, &cfg,
        capture_buf,
        &adc_hw->fifo,
        CAPTURE_DEPTH,
        true
    );

    adc_run(true);
    dma_channel_wait_for_finish_blocking(dma_chan);
    adc_run(false);
    adc_fifo_drain();
    dma_channel_unclaim(dma_chan);

    printf("ADC capture complete.\n");
    fflush(stdout);

    ready_for_next = true;
}

int main() {
    stdio_usb_init();
    sleep_ms(2000); // Let USB CDC settle on host

    // Setup LED (optional status)
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    gpio_put(PICO_DEFAULT_LED_PIN, 0);

    // Setup trigger GPIO 0
    gpio_init(TRIGGER_GPIO);
    gpio_set_dir(TRIGGER_GPIO, GPIO_OUT);
    gpio_put(TRIGGER_GPIO, 0);

    // Start 1 kHz square wave on GPIO 0
    static struct repeating_timer trigger_timer;
    add_repeating_timer_us(-500, trigger_callback, NULL, &trigger_timer);

    printf("Pico is ready. Send 's' to sample, 'd' to download.\n");
    fflush(stdout);

    while (true) {
        int c = getchar_timeout_us(0);
        if (c == 's') {
            if (ready_for_next) {
                printf("Starting ADC capture...\n");
                fflush(stdout);
                ready_for_next = false;
                start_adc_capture();
                printf("Done. Send 'd' to download.\n");
                fflush(stdout);
            } else {
                printf("Still busy...\n");
                fflush(stdout);
            }
} else if (c == 'd') {
    printf("BEGIN\n");
    fflush(stdout);
    fwrite(capture_buf, sizeof(uint16_t), CAPTURE_DEPTH, stdout);
    fflush(stdout);
}

        tight_loop_contents();
    }

    return 0;
}
