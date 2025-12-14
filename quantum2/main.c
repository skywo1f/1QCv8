#include <stdio.h>
#include <stdlib.h>
#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/adc.h"
#include "hardware/dma.h"
#include "timings.h"

#define LED_PIN 25
#define P_PIN 4
#define M_PIN 5
#define POL_PIN 6
#define SHORTPOL_PIN 7
#define TENABLE_PIN 8
#define SHORTRECV_PIN 9
#define RENABLE_PIN 10
#define ADC_TIMING_PIN 2

#define CAPTURE_CHANNEL 0
#define CAPTURE_DEPTH 50000

volatile bool ready_for_next = true;
volatile bool adc_pending = false;
bool include_initial_pulses = true;

// --- Rabi pulse control ---
volatile int rabi_pulses = 8;   // default if user presses 's'
typedef struct {
    int totalTime_us;           // what you currently pass in timings[1]
    int pulses;                 // how many pulses to send
} rabi_params_t;

static rabi_params_t rabi_params;

static uint16_t capture_buf[CAPTURE_DEPTH];
int64_t last_dma_us = 0;
float last_sample_rate = 0.0f;

int64_t send_signal_callback(alarm_id_t id, void *user_data) {
    int totalTime = (int)(uintptr_t)user_data;
    int longDelay = 2 * totalTime / 5;
    int shortDelay = totalTime / 10;

    for (int i = 0; i < 8; i++) {
        gpio_put(P_PIN, i % 2 == 0);
        gpio_put(M_PIN, i % 2 != 0);
        busy_wait_us(longDelay);
        gpio_put(P_PIN, 0);
        gpio_put(M_PIN, 0);
        busy_wait_us(shortDelay);
    }
    return 0;
}

int64_t send_signal_180_callback(alarm_id_t id, void *user_data) {
    int totalTime = (int)(uintptr_t)user_data;
    int longDelay = 2 * totalTime / 5;
    int shortDelay = totalTime / 10;

    for (int i = 0; i < 16; i++) {
        gpio_put(P_PIN, i % 2 == 0);
        gpio_put(M_PIN, i % 2 != 0);
        busy_wait_us(longDelay);
        gpio_put(P_PIN, 0);
        gpio_put(M_PIN, 0);
        busy_wait_us(shortDelay);
    }
    return 0;
}


int64_t send_signal_with_echo_callback(alarm_id_t id, void *user_data) {
    int totalTime = (int)(uintptr_t)user_data;
    int longDelay = 2 * totalTime / 5;
    int shortDelay = totalTime / 10;

    // First pulse train: 8 pulses (original)
    for (int i = 0; i < 8; i++) {
        gpio_put(P_PIN, i % 2 == 0);
        gpio_put(M_PIN, i % 2 != 0);
        busy_wait_us(longDelay);
        gpio_put(P_PIN, 0);
        gpio_put(M_PIN, 0);
        busy_wait_us(shortDelay);
    }

    // Wait 5 ms (5000 µs)
    busy_wait_us(15000);

    // Second pulse train: 16 pulses (twice as many)
    for (int i = 0; i < 16; i++) {
        gpio_put(P_PIN, i % 2 == 0);
        gpio_put(M_PIN, i % 2 != 0);
        busy_wait_us(longDelay);
        gpio_put(P_PIN, 0);
        gpio_put(M_PIN, 0);
        busy_wait_us(shortDelay);
    }

    return 0;
}

int64_t send_signal_rabi_callback(alarm_id_t id, void *user_data) {
    (void)id;
    rabi_params_t *p = (rabi_params_t *)user_data;

    int totalTime = p->totalTime_us;
    int longDelay  = (2 * totalTime) / 5;
    int shortDelay = totalTime / 10;

    int n = p->pulses;
    if (n <= 0) n = 1;  // safety clamp

    for (int i = 0; i < n; i++) {
        gpio_put(P_PIN, (i % 2) == 0);
        gpio_put(M_PIN, (i % 2) != 0);
        busy_wait_us(longDelay);
        gpio_put(P_PIN, 0);
        gpio_put(M_PIN, 0);
        busy_wait_us(shortDelay);
    }
    return 0;
}


int64_t start_adc_callback(alarm_id_t id, void *user_data) {
    (void)user_data;
    adc_pending = true;
    return 0;
}

void start_adc_capture() {
    gpio_put(ADC_TIMING_PIN, 0);
    gpio_put(LED_PIN, 0);

    gpio_put(ADC_TIMING_PIN, 1);
    gpio_put(LED_PIN, 1);

    adc_gpio_init(26 + CAPTURE_CHANNEL);
    adc_init();
    adc_select_input(CAPTURE_CHANNEL);
    adc_fifo_setup(true, true, 1, false, false);
    adc_set_clkdiv(0);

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

    absolute_time_t start_time = get_absolute_time();
    adc_run(true);
    dma_channel_wait_for_finish_blocking(dma_chan);
    adc_run(false);
    adc_fifo_drain();
    gpio_put(ADC_TIMING_PIN, 0);

    absolute_time_t end_time = get_absolute_time();
    last_dma_us = absolute_time_diff_us(start_time, end_time);
    last_sample_rate = CAPTURE_DEPTH / (last_dma_us / 1e6f);

    if (adc_hw->fcs & ADC_FCS_ERR_BITS) {
        printf("ADC FIFO ERROR detected!\n");
    }

    uint16_t min_val = 0xFFFF;
    uint16_t max_val = 0;
    for (int i = 0; i < CAPTURE_DEPTH; ++i) {
        if (capture_buf[i] < min_val) min_val = capture_buf[i];
        if (capture_buf[i] > max_val) max_val = capture_buf[i];
    }

    printf("Min ADC value: %u\n", min_val);
    printf("Max ADC value: %u\n", max_val);
    printf("Sample preview: ");
    for (int i = 0; i < 10; ++i) {
        printf("%u ", capture_buf[i]);
    }
    printf("\n");
    fflush(stdout);

    dma_channel_unclaim(dma_chan);
    ready_for_next = true;
}

#define SIMPLE_CALLBACK(name, pin, state) \
    int64_t name##_callback(alarm_id_t id, void *user_data) { \
        gpio_put(pin, state); return 0; \
    }

SIMPLE_CALLBACK(start_pol, POL_PIN, 1)
SIMPLE_CALLBACK(end_pol, POL_PIN, 0)
SIMPLE_CALLBACK(short_recv_on, SHORTRECV_PIN, 1)
SIMPLE_CALLBACK(short_recv_off, SHORTRECV_PIN, 0)
SIMPLE_CALLBACK(transmitter_enable_on, TENABLE_PIN, 1)
SIMPLE_CALLBACK(transmitter_enable_off, TENABLE_PIN, 0)
SIMPLE_CALLBACK(receiver_enable_on, RENABLE_PIN, 1)
SIMPLE_CALLBACK(receiver_enable_off, RENABLE_PIN, 0)
SIMPLE_CALLBACK(shortpol_on, SHORTPOL_PIN, 1)
SIMPLE_CALLBACK(shortpol_off, SHORTPOL_PIN, 0)

void setAlarms(const int *timings) {
    gpio_init(P_PIN); gpio_set_dir(P_PIN, GPIO_OUT);
    gpio_init(M_PIN); gpio_set_dir(M_PIN, GPIO_OUT);
    gpio_init(POL_PIN); gpio_set_dir(POL_PIN, GPIO_OUT);
    gpio_init(SHORTPOL_PIN); gpio_set_dir(SHORTPOL_PIN, GPIO_OUT);
    gpio_init(TENABLE_PIN); gpio_set_dir(TENABLE_PIN, GPIO_OUT);
    gpio_init(SHORTRECV_PIN); gpio_set_dir(SHORTRECV_PIN, GPIO_OUT);
    gpio_init(RENABLE_PIN); gpio_set_dir(RENABLE_PIN, GPIO_OUT);

    if (include_initial_pulses) {
//        add_alarm_in_ms(timings[0], send_signal_callback, (void *)(uintptr_t)timings[1], true);
 //       add_alarm_in_ms(timings[0], send_signal_with_echo_callback, (void *)(uintptr_t)timings[1], true);
//        add_alarm_in_ms(timings[0], send_signal_180_callback, (void *)(uintptr_t)timings[1], true);
        
        // New: pass both totalTime and pulse count via a small struct
        rabi_params.totalTime_us = timings[1];
        rabi_params.pulses       = rabi_pulses;
        add_alarm_in_ms(timings[0], send_signal_rabi_callback, &rabi_params, true);

    }

    add_alarm_in_ms(timings[2], start_pol_callback, NULL, true);
    add_alarm_in_ms(timings[3], end_pol_callback, NULL, true);
    add_alarm_in_ms(timings[4], shortpol_on_callback, NULL, true);
    add_alarm_in_ms(timings[5], shortpol_off_callback, NULL, true);
    add_alarm_in_ms(timings[6], transmitter_enable_on_callback, NULL, true);
    add_alarm_in_ms(timings[7], transmitter_enable_off_callback, NULL, true);
    add_alarm_in_ms(timings[8], short_recv_on_callback, NULL, true);
    add_alarm_in_ms(timings[9], short_recv_off_callback, NULL, true);
    add_alarm_in_ms(timings[10], receiver_enable_on_callback, NULL, true);
    add_alarm_in_ms(timings[11], receiver_enable_off_callback, NULL, true);
    add_alarm_in_ms(timings[12], start_adc_callback, (void *)(uintptr_t)timings[13], true);
}

int main() {
    stdio_usb_init();
    sleep_ms(2000);

    gpio_init(ADC_TIMING_PIN);
    gpio_set_dir(ADC_TIMING_PIN, GPIO_OUT);
    gpio_put(ADC_TIMING_PIN, 0);

    gpio_init(LED_PIN);
    gpio_set_dir(LED_PIN, GPIO_OUT);
    gpio_put(LED_PIN, 0);

    printf("Pico online. Send 's' (default %d pulses), 'n' (no pulses), a number then Enter for custom pulses, or 'd' (download).\n", rabi_pulses);
    fflush(stdout);
    // Simple number input state
    int num_value = 0;
    bool num_active = false;
while (true) {
    int c = getchar_timeout_us(0);

    if (c != PICO_ERROR_TIMEOUT) {
        if (c == 's' || c == 'n') {
            // cancel any partial numeric entry
            num_value = 0;
            num_active = false;

            if (ready_for_next) {
                include_initial_pulses = (c == 's');
                printf("Trigger received. Running experiment %s initial pulses (pulses=%d)...\n",
                       include_initial_pulses ? "WITH" : "WITHOUT", rabi_pulses);
                fflush(stdout);
                ready_for_next = false;
                setAlarms(timings);
            } else {
                printf("Still running. Please wait...\n");
                fflush(stdout);
            }
        } else if (c == 'd') {
            printf("ADC DMA complete.\n");
            printf("Duration: %lld us\n", last_dma_us);
            printf("Effective sample rate: %.2f samples/sec\n", last_sample_rate);

            uint16_t min_val = 0xFFFF, max_val = 0;
            for (int i = 0; i < CAPTURE_DEPTH; ++i) {
                if (capture_buf[i] < min_val) min_val = capture_buf[i];
                if (capture_buf[i] > max_val) max_val = capture_buf[i];
            }
            printf("Min ADC value: %u\n", min_val);
            printf("Max ADC value: %u\n", max_val);
            printf("Sample preview: ");
            for (int i = 0; i < 10; ++i) {
                printf("%u ", capture_buf[i]);
            }
            printf("\n");

            printf("BEGIN\n");
            fflush(stdout);

            for (int i = 0; i < CAPTURE_DEPTH; ++i) {
                printf("%u\n", capture_buf[i]);
            }

            printf("DONE\n");
            fflush(stdout);
        } else if (c >= '0' && c <= '9') {
            // accumulate multi-digit number
            num_active = true;
            int digit = c - '0';
            if (num_value <= 100000) {           // guard against overflow
                num_value = num_value * 10 + digit;
            }
        } else if (c == '\n' || c == '\r') {
            // finalize numeric entry and trigger run
            if (num_active) {
                int requested = num_value;
                if (requested < 1) requested = 1;
                if (requested > 2000) requested = 2000; // sanity cap

                if (ready_for_next) {
                    include_initial_pulses = true;  // numeric mode uses pulses
                    rabi_pulses = requested;

                    printf("Trigger received. Running experiment WITH %d Rabi pulses...\n", rabi_pulses);
                    fflush(stdout);
                    ready_for_next = false;
                    setAlarms(timings);
                } else {
                    printf("Still running. Please wait...\n");
                    fflush(stdout);
                }

                num_value = 0;
                num_active = false;
            }
        } else if (c == 8 || c == 127) {
            // optional: backspace
            if (num_active) num_value /= 10;
        } else {
            // ignore any other character
        }
    }

    if (adc_pending) {
        adc_pending = false;
        start_adc_capture();
    }

    tight_loop_contents();
}


    return 0;
}
