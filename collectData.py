import serial
import time
import numpy as np
import matplotlib.pyplot as plt
import os

PORT = 'COM13  '
BAUDRATE = 115200
TIMEOUT = 10
NUM_RUNS = 10

SAVE_DIR = "data8Board3"  # Main data directory


def run_experiment(ser, trigger_cmd: bytes, label: str):
    print(f"\n=== Running experiment: {label} ===")

    # Reset buffer and trigger
    ser.reset_input_buffer()
    ser.write(trigger_cmd)
    time.sleep(6.2)

    # Request data
    ser.reset_input_buffer()
    ser.write(b'd')

    # Wait for 'BEGIN' marker
    print("Waiting for 'BEGIN' marker...")
    while True:
        line = ser.readline()
        if line:
            decoded = line.decode(errors='ignore').strip()
            print(f"[Pico] {decoded}")
            if "BEGIN" in decoded:
                break

    # Read ADC samples
    print("Reading ADC data...")
    samples = []
    start_time = time.time()
    while True:
        line = ser.readline()
        if not line and (time.time() - start_time) > TIMEOUT:
            print("Timeout waiting for DONE.")
            break

        decoded = line.decode(errors='ignore').strip()

        if decoded == "DONE":
            print("[Pico post] DONE")
            break

        try:
            val = int(decoded)
            samples.append(val)
        except ValueError:
            if decoded:
                print(f"[Bad line] {decoded}")

    return np.array(samples)


def save_dataset(samples, condition: str, run_number: int):
    folder = os.path.join(SAVE_DIR, condition)
    os.makedirs(folder, exist_ok=True)
    filename = f"run_{run_number:02d}.npy"
    path = os.path.join(folder, filename)
    np.save(path, samples)
    print(f"Saved: {path}")


# === Main Sequence ===
ser = serial.Serial(PORT, BAUDRATE, timeout=0.1)
time.sleep(2)

for i in range(NUM_RUNS):
    samples = run_experiment(ser, b's', f"With Pulses Run {i+1}")
    if len(samples):
        save_dataset(samples, "with", i + 1)
    time.sleep(2)

print("\n--- Waiting before starting 'no pulse' experiments ---\n")
time.sleep(5)

for i in range(NUM_RUNS):
    samples = run_experiment(ser, b'n', f"Without Pulses Run {i+1}")
    if len(samples):
        save_dataset(samples, "without", i + 1)
    time.sleep(2)

ser.close()
print("\n✅ All datasets captured and saved.")