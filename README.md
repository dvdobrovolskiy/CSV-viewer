# CSV Viewer

Very small read-only CSV/TSV viewer in pure C for Windows.

Features:

- fast in-memory parsing
- fixed-grid drawing with native scrollbars
- single-cell selection
- copy selected cell with `Ctrl+C` or double click
- open by `Ctrl+O`
- open by drag and drop
- open by passing file path on the command line

Build with the Visual Studio developer command prompt:

```bat
build.bat
```

Or with CMake:

```bat
cmake -S . -B build
cmake --build build --config Release
```

Run:

```bat
build\csv_viewer.exe
build\csv_viewer.exe data.csv
```

Notes:

- the core table model and parser are kept separate from the Win32 shell to make a Linux port easier later
- this is a viewer only, no editing
