// timings.h
#ifndef TIMINGS_H
#define TIMINGS_H

// These timings are critical — do not modify unless you understand the consequences.
const int timings[14] = {
    3096,   // [0] Delay before sending the signal (ms) 3100
    469,    // [1] Duration of the signal pulse (us)

    20,     // [2] Start polarization (POL_PIN ON)
    2900,   // [3] End polarization (POL_PIN OFF)2900

    3050,   // [4] SHORTPOL ON 3050
    5700,   // [5] SHORTPOL OFF 5700

    3062,   // [6] TENABLE ON
    3105,   // [7] TENABLE OFF

    25,     // [8] SHORTRECV ON
    3060,   // [9] SHORTRECV OFF

    3102,   // [10] RENABLE ON
    5500,   // [11] RENABLE OFF

    3095,   // [12] Start ADC 3095
    3000     // [13] ADC capture duration (ms)
};

#endif // TIMINGS_H
