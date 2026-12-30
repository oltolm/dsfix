# DSfix Developer Readme

## Changes in this fork

By this fork I mean [https://github.com/oltolm/dsfix](https://github.com/oltolm/dsfix). I have modified the code to compile with the 32-bit version of the Mingw-w64 GCC 9.1.

\- oltolm

## Original Introduction

This file is intended for developers who want to improve DSfix or use it as a base for other modifications.
All the source code is released under the conditions of the GPLv3, except for:
- SuperFastHash
- SMAA
which have their own licensing terms included.
Note that the code base is currently in quite a terrible state. 
TODO.txt" lists some of the things that should be done to improve it in the "Cleanup" section.
Also note that I would prefer for no one except myself to make binary releases of DSfix for now, 
simply to keep things easier to track for people and reduce confusion.
Additionally, if you start working on some feature, I'd appreciate if you contacted me, so that we don't duplicate effort.

\- Peter

## Building

DSfix has to be a 32-bit DLL. It is built with the MINGW32 GCC from [MSYS2](https://www.msys2.org/).
MSYS2 does not provide a 32-bit CMake anymore, the one from UCRT64 works too:

```sh
pacman -S git mingw-w64-i686-gcc mingw-w64-i686-ninja mingw-w64-ucrt-x86_64-cmake
```

In the MINGW32 shell:

```sh
/ucrt64/bin/cmake --preset gcc
/ucrt64/bin/cmake --build out/build/gcc
/ucrt64/bin/cpack --config out/build/gcc/CPackConfig.cmake
```

## Releasing

Set the version in `CMakeLists.txt`, commit, and push a tag with the same version, e.g. `v2.6.5`.
GitHub Actions builds the package and creates the release.

## File Overview
- The "DATA" folder contains the files for distribution, including .inis, effects & textures
- "TODO.txt" contains a list of open & closed TODOs, look here if you want to find something to work on
- "main.*" includes the main function & a few utilities
- The "d3d9*" files implement d3d wrapping
- The "dinput*" files are very straightforward dinput wrapping
- "Detouring.*" files implement function overriding using the Detours library
- "KeyActions.*" files implement keybindings, together with the Xmacro files "Keys.def" & "Actions.def"
- "SaveManager.*" files implement save backup management
- "WindowManager.*" files implement window management (cursor hiding & capturing, borderless fullscreen)
- "RenderstateManager.*" is where most of the magic happens, implements detection & rerouting of the games' rendering pipeline state
- "SMAA.*", "VSSAO.*", "GAUSS.*" & "Hud.*" are effects optionally used during rendering (derive from the base Effect)
- "Textures.def" is a database of known texture hashes
