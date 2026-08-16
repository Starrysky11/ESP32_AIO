# ESP32_AIO

This repository contains firmware and tests for ESP32 AIO project.

Structure:
- `src/` main application code
- `lib/` external libraries
- `test/` test sketches
- `platformio.ini` PlatformIO configuration

Build with PlatformIO (VS Code PlatformIO):

```bash
platformio run -e esp32-s3-devkitc-1
```

To run tests (uploads to device):

```bash
platformio test -e esp32-s3-devkitc-1
```
