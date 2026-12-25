# teeRade

Trading application in C++26 and Dear ImGui.

## Requirements

- `gcc` and `g++` 16 or newer (C11, C++26, `libstdc++.modules.json`)
- `ninja` 1.10 or newer
- `clangd` 23 or newer (optional, for LSP)
- `mold` or `lld` (optional, auto-detected for linking)

## Build

1. Compile the build generator:

   ```sh
   gcc -O2 gen.c -o gen
   ```

2. Generate `build.ninja`, `compile_commands.json`, and `.clangd`, then build `./teeRade`:

   ```sh
   ./gen -O0
   ninja
   ```

   Or pass `run` to generate, build, and execute `./teeRade`:

   ```sh
   ./gen -O0 run
   ```

## Generator Arguments

- `run`: Run `ninja` and execute `./teeRade` (`teeRade.exe` on Windows).
- `clear` / `--clear`: Suppress `gen` output and pass `--quiet` to `ninja`.
- All other arguments are forwarded:
  - `-l*`, `-L*`, `-Wl,*`, `-shared`, `-static`, `-static-libgcc`, `-static-libstdc++`, `-rdynamic`: Linker only.
  - `-fsanitize=*`, `-pthread`, `-pg`: C, C++, and linker.
  - `-O*`, `-g*`, `-D*`, `-U*`, `-I*`: C and C++.
  - Remaining flags: C++ only.

Example:

```sh
./gen -O2 -Wall clear run
```

## Project Layout

- `src/`: Project `.cpp` and `.cppm` files.
- `vendor/`: Third-party C/C++ sources and headers (for example `vendor/imgui/`). Subdirectories containing headers are added as `-I` include paths.
- `build/`: Intermediate `.o`, `.gcm`, `.d`, `modmap`, and `modules.dd` files.
- `./teeRade`: Output binary.

Re-run `./gen` after adding or removing source files or changing flags. Edits to existing files and `import` statements are tracked by `ninja`.

## clangd

`./gen` writes `compile_commands.json` and `.clangd` at the repository root. Launch `clangd` with `--experimental-modules-support`:

```sh
clangd --experimental-modules-support
```
