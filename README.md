# Hyko Engine

A 2D game engine and editor written in C++20 and OpenGL.

## Features

- **2D Rendering (`Renderer2D`)**: Batched 2D renderer with sprites, sprite sheets, tilemaps, vector primitive shapes (`Square`, `Circle`, `Triangle`, `Diamond`, `Hexagon`, `Star`), particle emitters, sorting layers with optional Y-sorting, and TrueType text rendering.
- **Editor**: Docking ImGui editor with a Scene Viewport (pan/zoom, translate/rotate/scale gizmos, play/stop mode), searchable Hierarchy creation menu, Inspector, Content Browser, Sprite Editor, Input Editor, Performance Monitor, and Console.
- **Physics**: Box2D 3.x integration with `BoxCollider`, `Rigidbody` (Static, Kinematic, Dynamic), sensors, one-way platforms, and collision callbacks.
- **Animation**: Frame-based sprite clip playback and parameter-driven `Animator` state machines.
- **UI**: Camera-anchored in-game UI widgets (`Panel`, `Label`, `Button`, `Bar`).
- **Scripting**: Hot-reloadable C++ game scripts compiled as shared libraries, with inspector-exposed fields and a full engine API (see [`docs/SCRIPTING.md`](docs/SCRIPTING.md)).
- **Serialization & Prefabs**: JSON scene serialization and reusable entity hierarchy prefabs.
- **Audio & Input**: `miniaudio` audio engine and action-mapped keyboard/mouse/gamepad input via GLFW.

## Repository Structure

```
engine/       Core C++20 engine library (`hyko`)
editor/       ImGui-based scene and asset editor
runtime/      Standalone game runtime (`hyko_runtime`)
tests/        Engine subsystem tests
docs/         Documentation (e.g. scripting guide)
assets/       Built-in shaders, fonts, and default assets
third_party/  Vendored dependencies (GLAD, stb)
cmake/        CMake helper modules (warnings, sanitizers, runtime)
```

## Building

### Prerequisites

- CMake 3.24+
- Ninja (recommended)
- C++20 compiler (MSYS2 UCRT64 `gcc`/`g++` or CLANG64 `clang`/`clang++` on Windows)
- Git (dependencies are fetched automatically via CMake `FetchContent`: GLFW, Dear ImGui, GLM, nlohmann/json, miniaudio, Box2D)

### Configure & Build

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
cmake --build build
```

> **Note:** On Windows MSYS2, UCRT64 GCC does not support AddressSanitizer. For a sanitized debug build, put MSYS2 CLANG64 on `PATH` and pass `-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++`.

### Running

```bash
./build/editor/editor            # Launch the editor
./build/runtime/hyko_runtime     # Launch the standalone runtime
```
