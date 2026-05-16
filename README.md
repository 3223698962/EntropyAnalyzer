# Entropy Analyzer

Native C++/WUI folder entropy analyzer.

## Build

```powershell
.\build_wui.ps1
```

## Run

```powershell
.\build-wui-manual\EntropyAnalyzerWui.exe
```

## Current Features

- WUI-only native Windows UI.
- Native Windows folder picker via the `Browse...` button.
- C++ multi-threaded folder scanner.
- Level 1/2/3 scan depth and sampling profiles.
- Level 1 scans only files directly inside the selected folder; Level 2 and 3 include subdirectories.
- Large-file divide-and-sample strategy: head, middle, and tail blocks.
- File type separation: archive, encrypted, media, document, executable, other.
- Classification without a reason column: suspicious, review, expected high, normal, error.
- Filters: status, file type, minimum entropy, maximum entropy.
- CSV export for the currently filtered result set, named like `entropy-results-YYYYMMDD-HHMMSS.csv`.
- The result list renders at most 5,000 visible rows for responsiveness; CSV export still includes all filtered rows.

## Algorithms

The scanner now combines several signals:

- Shannon entropy.
- Chi-square distance from uniform byte distribution.
- Printable-byte ratio.
- Zero-byte ratio.
- RLE compression score.

This avoids treating every high-entropy file the same. Known compressed/media/encrypted formats are separated as `Expected High`; high entropy with random-like distribution in unknown files is treated as more suspicious.

## GPU

The app detects the best DirectX/DXGI GPU adapter and displays it in the UI. Scanning remains CPU multi-threaded by default because entropy over many small files is usually I/O-bound and CPU-cache friendly; GPU transfer and dispatch overhead can be slower unless batching very large buffers.

Future GPU path: batch large sampled buffers into a DirectCompute/D3D12 compute shader and keep small files on CPU.
