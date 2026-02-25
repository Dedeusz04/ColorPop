# ColorPop

A desktop image processing application that applies a selective color (color pop) effect. Pixels matching a chosen color are preserved, while the rest of the image is converted to grayscale. The core pixel-processing algorithm is implemented in two interchangeable DLL libraries -- one written in x64 Assembly (MASM) and one in C++ -- allowing direct performance comparison between the two.

## Features

- Interactive GUI built with OpenCV HighGUI
- Color selection by clicking on the image or entering RGB values manually
- Adjustable tolerance (Euclidean distance in RGB space) and grayscale brightness offset
- Multithreaded processing with a configurable number of threads
- Runtime switching between ASM and C++ processing libraries
- Native Windows file dialogs for loading / saving images

## Project Structure

```
Colorpop/           Main application (C++, OpenCV)
  main.cpp           GUI, DLL loading, threading orchestration
ColorPopAsmDLL/     Processing library in x64 Assembly (MASM)
  colorpop.asm       SSE-based pixel processing (4 pixels per iteration)
  colorpop.def       DLL export definitions
ColorPopCppDLL/     Processing library in C++
  ColorPopCppDLL.cpp Equivalent pixel processing in C++
```

## Algorithm

1. For each pixel, compute the squared Euclidean distance to the target color in BGR space.
2. If the distance is within the tolerance threshold, keep the original color.
3. Otherwise, convert the pixel to grayscale using ITU-R BT.601 weights (0.299 R + 0.587 G + 0.114 B), apply an optional brightness offset, and clamp to [0, 255].

The ASM implementation processes four BGRA pixels simultaneously using 128-bit SSE registers.

## Build Requirements

- Windows 10/11 (x64)
- Visual Studio 2019 or later with MSVC and MASM enabled
- OpenCV 4.x (linked via the project's `.vcxproj` configuration)

## Building

1. Open `Colorpop.sln` in Visual Studio.
2. Make sure the OpenCV include and library paths are configured in project properties (or set the `OPENCV_DIR` environment variable).
3. Build the solution in **x64 Release** (or Debug) mode. The output places `ColorPopAsmDLL.dll` and `ColorPopCppDLL.dll` next to the main executable.

## Running

Launch `Colorpop.exe`. Both DLL files must be in the same directory as the executable.

## Documentation

A detailed project report is included in the repository [Raport końcowy JA Bartosz Kępa.pdf].('Raport końcowy JA Bartosz Kępa.pdf'). It covers the theoretical background, full algorithm description, implementation details, performance benchmarks, and analysis of results.
