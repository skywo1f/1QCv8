import numpy as np
import matplotlib.pyplot as plt
import os

DATA_DIR = "data8board3"
LABELS = ["with", "without"]
START_INDEX = 15000
END_INDEX = 50000


def load_datasets(label):
    path = os.path.join(DATA_DIR, label)
    files = sorted([f for f in os.listdir(path) if f.endswith(".npy")])
    datasets = []

    for f in files:
        data = np.load(os.path.join(path, f))
        datasets.append(data)

    if not datasets:
        raise ValueError(f"No data found for label: {label}")

    # Ensure all datasets are the same length
    min_len = min(len(d) for d in datasets)
    datasets_trimmed = [d[:min_len] for d in datasets]

    # Limit to time points
    datasets_windowed = [d[START_INDEX:END_INDEX] for d in datasets_trimmed]

    print(f"Loaded {len(datasets_windowed)} runs for '{label}' (windowed to {END_INDEX - START_INDEX} samples).")

    # Print a snippet of the raw data (first 5 samples of the first dataset)
    print(f"Sample raw data for '{label}':\n{datasets_windowed[0][:]}\n")
    for i in range(len(datasets_windowed[0][:])):
        print(datasets_windowed[0][i])
    return np.array(datasets_windowed)


def average_time_domain(datasets):
    return np.mean(datasets, axis=0)


def compute_fft(samples):
    centered = samples - np.mean(samples)
    window = np.hanning(len(centered))
    windowed = centered * window
    fft_result = np.fft.fft(windowed)
    fft_magnitude = np.abs(fft_result)[:len(fft_result) // 2]
    fft_freqs = np.fft.fftfreq(len(windowed), d=1)[:len(fft_result) // 2]
    return fft_freqs, fft_magnitude


def main():
    avg_signals = {}
    fft_results = {}
    for label in LABELS:
        datasets = load_datasets(label)
        avg = average_time_domain(datasets)

        avg_signals[label] = avg

        freqs, magnitude = compute_fft(avg)
        fft_results[label] = (freqs, magnitude)

    # Plot time-domain average
    plt.figure()
    for label in LABELS:
        plt.plot(avg_signals[label], label=label.capitalize())
    plt.title("Averaged Time-Domain Signals (Windowed)")
    plt.xlabel("Sample Index (Offset)")
    plt.ylabel("ADC Value")
    plt.legend()
    plt.grid(True)
    plt.tight_layout()

    # Plot FFTs
    plt.figure()
    for label in LABELS:
        freqs, mag = fft_results[label]
        plt.plot(freqs, mag, label=label.capitalize())
    plt.title("FFT of Averaged Signals (Windowed)")
    plt.xlabel("Frequency (normalized units)")
    plt.ylabel("Magnitude")
    plt.legend()
    plt.grid(True)
    plt.tight_layout()

    plt.show()


if __name__ == "__main__":
    main()