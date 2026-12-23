---
name: add-third-party-dependency
description: Add or update a pinned third-party library in White Wolf Engine. Use when a feature needs a new library (glTF loading, image loading, UI, audio, physics, testing) or when changing the version of an existing one.
---

# Add or update a third-party dependency

## 1. Choose

- The required stack is fixed by `WhiteWolfEngine.md` (GLFW, NVRHI with Vulkan, glm, miniaudio, Project Chrono). Do not substitute these.
- For anything else, prefer a small, widely used, actively maintained library with a permissive licence (MIT, BSD, zlib, Apache-2.0, BSL-1.0, public domain). No GPL or LGPL code.
- Check that the feature cannot reasonably be done with the C++20 standard library or a dependency the project already has.

## 2. Pin

Find the commit that the release tag points to:

```
git ls-remote --tags https://github.com/<owner>/<repository>
```

Use the peeled commit (the line ending in `^{}`) when the tag is annotated.

Declare the dependency in the right CMake file:

| Used by | Declare it in |
| --- | --- |
| Tests only | `CMake/WhiteWolfThirdPartyTesting.cmake` |
| A plugin | That plugin's `CMakeLists.txt`, or a file of its own that only that includes, as `Plugins/ChronoPhysics/CMake/Chrono.cmake`: `Plugins/CMakeLists.txt` adds the plugin only while its `WW_PLUGIN_<NAME>` option is on, so a disabled plugin fetches nothing |
| The engine, editor or runtime | `CMake/WhiteWolfThirdParty.cmake` |

Follow this pattern exactly:

```cmake
# <name>: <what it is used for> (<licence>). Release <tag>.
set(<NAME>_BUILD_TESTS OFF CACHE BOOL "" FORCE)      # turn off the library's tests, examples and install rules
FetchContent_Declare(<name>
    GIT_REPOSITORY https://github.com/<owner>/<repository>.git
    GIT_TAG <full 40-character commit SHA>
    SYSTEM)
FetchContent_MakeAvailable(<name>)
```

- Always pin a full commit SHA, never a branch or a bare tag name. A large repository may be fetched as GitHub's archive of the pinned commit instead, `URL https://github.com/<owner>/<repository>/archive/<SHA>.tar.gz` with `URL_HASH SHA256=<hash>`: download it twice and compare the hashes before pinning one (D-005, D-124).
- Always pass `SYSTEM` so the library's headers cannot break warnings-as-errors.
- Never copy third-party source files into the repository by hand.

A library that cannot be a subproject, because its CMake uses `CMAKE_SOURCE_DIR` or `CMAKE_BINARY_DIR` or changes targets that are not its own, is downloaded only and built as a project of its own, as Project Chrono is (D-124, `Plugins/ChronoPhysics/CMake/`):

- Declare it with `SOURCE_SUBDIR WhiteWolfDownloadOnly`, a directory that has no `CMakeLists.txt`, so that `FetchContent_MakeAvailable` downloads and adds nothing.
- Configure it with `execute_process` at configure time, with the engine's generator and compilers and its options in a script given with `-C`, and only when a stamp of what decides its build has changed.
- Build it with a custom target for the configuration that is built, which keeps its files in `_deps/<name>-install/<Config>` with a stamp, and on Windows copies its DLL into `ww_get_binary_directory()`.
- Link it through an `IMPORTED` target written by hand, with its include directories and the definitions that decide how its types are laid out, and none of its compile or link options: those that a library puts on its users switch warnings off in first-party code.
- In CI, build that target in a step of its own and keep its install directory in the cache, under a key that is a hash of exactly what its build stamp holds, restored after the configure that writes the configure's stamp: a key that misses something the stamp holds is found while the build runs again, and is then never saved.

A mistake of the pinned version that upstream has fixed since, and that cannot wait for a release, is fixed in the downloaded source while the engine is configured, as `Plugins/ChronoPhysics/CMake/ChronoSourceFixes.cmake` does for Chrono (D-124), with one call of `ww_fix_pinned_source` for each file, which replaces one text of it, as a second call for the same file would find neither of its hashes:

- Give it the text that is replaced, which the file has exactly once, upstream's text that replaces it, and two hashes, and write above the call what was wrong, in which version, and upstream's commit by hash, date and title.
- The hashes are the SHA-256 of the file's text without carriage returns, in small letters: of the pinned file, and of the same text with the replacement made. Take the first from a source as it was downloaded, before any fix, and work the second out from that text, not from what the function's error says that it made; then see that the configure accepts both.
- Test what the fix changes, and see that test fail against the library without the fix.
- When the pin moves, take out every fix that the new version has, and make the others anew where the file has changed, with new hashes: the configure stops while a file that is fixed has neither hash. A fix that is added, changed or taken out builds the library again, so the file is part of the key of its build.
- A fix that is changed or taken out while the pin stays is not undone in a build directory whose source has it: remove `chrono-src` and `chrono-subbuild` below `Build/<configure preset>/_deps/` there first, and the next configure downloads the source again. Otherwise a fix that was taken out stays in what is built there, and a fix that was changed stops the configure.

## 3. Contain

- Link it `PRIVATE` to the module that uses it unless its types are part of that module's public API.
- Keep third-party types out of engine public headers unless the specification says otherwise (glm is exposed; Chrono and Eigen never are).
- Do not apply `ww_apply_compiler_settings()` to third-party targets.

## 4. Record

Add an entry to `docs/DECISIONS.md` with the library, version, commit, licence, what it is used for, the alternatives considered and why this one was chosen. Update the dependency list in `README.md`.

## 5. Verify

Delete `Build/<configure preset>/` and run the workflow presets from the `build-and-test` skill, so the fetch and a from-scratch build are both proven. Then follow the `pre-commit-review` skill.
