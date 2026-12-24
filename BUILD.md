# Building AQOREA

## Requirements

- CMake 3.22 or newer
- A C++17 compiler: GCC 13 (tested), or Visual Studio 2022 (not yet tested)
- JUCE 8.0.10, downloaded by CMake or supplied with `-DJUCE_DIR=/path/to/JUCE`

On Ubuntu:

```sh
sudo apt install ninja-build libasound2-dev libfreetype-dev libfontconfig1-dev \
  libx11-dev libxext-dev libxrandr-dev libxinerama-dev libxcursor-dev \
  libxrender-dev libxcomposite-dev xvfb
```

## Linux

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## Windows 10

```bat
cmake -B build -A x64
cmake --build build --config Release
```

The plugin is written to `build/AQOREA_artefacts/Release/VST3/AQOREA.vst3`.

The Windows build has not been run. JUCE 8 does not support MinGW, so it could not be cross-compiled on the Linux development machine. `.github/workflows/build.yml` builds it on a GitHub runner if you push the project to GitHub.

## Tests

```sh
ctest --test-dir build --output-on-failure
xvfb-run -a ./build/aq_plugin_tests_artefacts/Release/aq_plugin_tests
```

Add `-DAQ_BUILD_TESTS=OFF` to build the plugin alone.

To see what the detector finds in your own files:

```sh
./build/aq_tests_artefacts/Release/aq_tests loop.wav vocal.flac
```

It prints the region count and up to 16 attack times for each mode.
