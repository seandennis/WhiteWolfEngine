---
name: build-and-test
description: Build White Wolf Engine and run its tests. Use when building, running the whole test suite or one test, checking a change on every supported preset, or diagnosing a build or test failure.
---

# Build and test White Wolf Engine

All commands run from the repository root. On Windows use a **Developer PowerShell for VS** (2022 or 2026) with `git` on the `PATH`; the developer shell does not add it (see "Toolchain" in `AGENTS.md`).

## 1. Pick the presets for this machine

| Machine | Workflow presets to run |
| --- | --- |
| Windows with Visual Studio 2022 or 2026 | `windows-debug`, `windows-release`, `windows-no-plugins-debug` |
| Linux (development cross-check) | `linux-gcc-debug`, `linux-gcc-release`, `linux-clang-debug`, `linux-sanitize`, `linux-gcc-no-plugins-debug` |

The `no-plugins` presets build and test with every plugin off, in a build directory of their own: the test suite must pass with every plugin enabled and with every plugin disabled.

Windows with MSVC is the product toolchain and the result that counts. The Linux presets only cross-check the code; they never replace a Windows run.

## 2. Build and test everything

Each command configures, builds and runs every test, and stops at the first failing step:

```
cmake --workflow --preset windows-debug
cmake --workflow --preset windows-release
cmake --workflow --preset windows-no-plugins-debug
```

On Linux, run all five:

```
cmake --workflow --preset linux-gcc-debug
cmake --workflow --preset linux-gcc-release
cmake --workflow --preset linux-clang-debug
cmake --workflow --preset linux-sanitize
cmake --workflow --preset linux-gcc-no-plugins-debug
```

The first build of a preset with the ChronoPhysics plugin also downloads and builds Project Chrono, which takes minutes for each configuration (`README.md` says how many) and is not done again until what decides Chrono's build changes (D-124).

Success is `100% tests passed` from every preset with no compiler warnings (warnings are errors). A test reported as `Skipped` is not a pass: read why and fix the cause. `CodeStyle.ClangFormat` is skipped only when clang-format 18 is missing.

## 3. Iterate faster

```
cmake --preset windows                    # configure once
cmake --build --preset windows-debug      # rebuild after edits
ctest --preset windows-debug              # run all tests
ctest --preset windows-debug -R EngineTests --output-on-failure
```

Run part of a test executable directly (doctest options):

```
Build\windows\Binaries\Debug\EngineTests.exe --list-test-suites
Build\windows\Binaries\Debug\EngineTests.exe --test-suite="FVersion"
Build\windows\Binaries\Debug\EngineTests.exe --test-case="*Parse*"
Build\windows\Binaries\Debug\EngineTests.exe --success          # also print passing assertions
```

On Linux the executables are at `Build/<configure preset>/Binaries/<Config>/EngineTests`.

One entry runs the compiler, on the scripts of projects that it makes: a session in which an agent makes a game, and one test case of `EditorTests` (D-136, D-140). It takes about a minute, and longer beside another build, and is run by itself after a change of `CMake/GameModule`, of `ww_add_game_module`, of the editor's `FScriptBuildCommands` or `FScriptBuild`, or of the `Script.*` commands:

```
ctest --preset windows-debug -R WhiteWolfEditor.BuildsScripts --output-on-failure
```

New source files need no CMake edit. On Windows, the build that first notices a new file writes the Visual Studio projects again but may not compile the file in that same run: build a second time, or run `cmake --preset windows` before building.

## 4. Diagnose failures

| Symptom | Cause and fix |
| --- | --- |
| `unresolved external symbol` (MSVC) or `undefined reference` when linking a test or another module | The symbol is not exported. Add the module API macro (`ENGINE_API`) to its declaration. |
| A warning stops the build | Fix the code. Do not disable the warning; see "Warnings" in `AGENTS.md`. |
| `No such preset` | The preset is for the other operating system; see the table in step 1. |
| Configure fails with `could not find git` | `git` is not on the `PATH`. Install Git for Windows or add the copy bundled with Visual Studio; see "Toolchain" in `AGENTS.md`. |
| Configure fails while fetching a dependency | The first configure needs internet access to GitHub. Retry when the network is available; never vendor a copy by hand. |
| Configure fails with `Project Chrono's configure failed` | Chrono's own configure, which the engine's runs, failed. The message ends with the end of what it printed; all of it is in `Build/<configure preset>/_deps/chrono-build/WhiteWolfConfigure.log`. The next configure starts Chrono's from nothing. |
| Configure fails with `did not leave CHRONO_HAS_CUDA undefined` (or Thrust, OpenMP or SIMD) | Chrono found something on this machine, such as the CUDA toolkit, that it would build its core with, which the plugin keeps out so that the core is the same everywhere (D-124). Find in `WhiteWolfConfigure.log` what it found, and keep it from Chrono in `Plugins/ChronoPhysics/CMake/Chrono.cmake`; never relax the check. |
| Configure fails with `did not keep CMAKE_CXX_FLAGS_DEBUG` (or `CMAKE_C_FLAGS_DEBUG`) | Chrono's cache holds other flags for Debug than `Plugins/ChronoPhysics/CMake/Chrono.cmake` asked for, as after an update of Chrono whose CMake sets them. Chrono's Debug is compiled with optimization, without which the plugin's tests take many times as long (D-124). Find in Chrono's CMake what sets them, and have `Chrono.cmake` give them so that they stay; never relax the check. |
| Configure fails with `Project Chrono's source cannot be fixed` | A file of the downloaded Chrono that `Plugins/ChronoPhysics/CMake/ChronoSourceFixes.cmake` fixes is neither the pinned one nor the fixed one; the message names it with its hash (D-124). After the pin has moved to a version that has the fix, take the fix out of that file; where the new version has not, make the fix anew for it. Where the downloaded source was changed or damaged, or was fixed there by an earlier form of a fix that has been changed since, remove `chrono-src` and `chrono-subbuild` below `Build/<configure preset>/_deps/`, and the next configure downloads it again (568 MiB). A message that says that the fix itself is wrong is about the texts and hashes in that file. |
| The build fails in `BuildChronoCore` with `Building Project Chrono's core library (Debug) failed` | Chrono's own build failed. What it printed is in `Build/<configure preset>/_deps/chrono-build/WhiteWolfBuild-Debug.log` (or `-Release.log`). A compiler that ran out of memory (C1060, C3859) is the usual cause: build again. A path that is too long means the repository is too deep: move it to a directory of at most about 100 characters. |
| Configure fails with `builds Project Chrono with a generator of several configurations only` | The build directory was configured without a preset, with a generator of one configuration. Configure with a preset, or with `-DWW_PLUGIN_CHRONO_PHYSICS=OFF` (D-124). |
| `CMake.RemovesStalePluginDescriptors` fails | `ww_remove_stale_plugin_descriptors` in `CMake/WhiteWolfModule.cmake` removed or kept a file that it should not have. The message names each such file; the directories it lays out are under `Build/<configure preset>/TestOutput/StalePluginDescriptors/`. |
| `CMake.FixesPinnedSources` fails | `ww_fix_pinned_source` in `Plugins/ChronoPhysics/CMake/ChronoSourceFixes.cmake` changed a file that it should not have, or left one that it should have fixed. The message names each case; its files are under `Build/<configure preset>/TestOutput/ChronoSourceFixes/`. |
| `CMake.BuildsPlugins` fails | `ww_add_plugin` in `CMake/WhiteWolfModule.cmake` took what it should refuse, refused it in other words, or refused a plugin that keeps every rule, or `CMake/WritePluginDescriptor.cmake` wrote or refused what it should not have. The message names each case; what the test lays out stays under `Build/<configure preset>/TestOutput/PluginBuild/`. |
| `CMake.BuildsGameModules` fails with `is not there: build the whole build, not a part of it` | The test game modules (`Engine/TestGameModules/`) or the engine were not built in this configuration. Build the whole build, or `EngineTests`, which is built after the modules. |
| A test fails with `the test game modules are not built` | They were not built in this configuration: only a part of the build was. Build `EngineTests`, which is built after them, or the whole build, not a single library. |
| A test of `FGameModule` fails with `was built for other headers of the engine`, or `is not the one that its stamp` | The test game modules are older than the engine or its headers, as after only the target `Engine` was built. Build `EngineTests`. |
| `CMake.BuildsGameModules` fails with another problem | The message names each file and value that is wrong. A value of `GameModule.json` comes from `Engine/CMakeLists.txt`, one of a stamp from `CMake/WriteGameModuleStamp.cmake` and `ww_add_game_module`; the files that the test lays out stay under `Build/<configure preset>/TestOutput/GameModuleBuild/`. |
| `WhiteWolfEditor.BuildsScripts` fails | The scripts of a project could not be built, or their module not loaded, or the editor answered an agent otherwise than it should. The output has every answer of the editor, one to a line, and then what the test case printed; the error of CMake at its end names the answer that is wrong or missing, by the `id` of its message in `Session.jsonl`; or quotes a line that is no answer, or says how many answers there were or with what the editor ended, which are about no single answer; or says that the test case failed, whose own message has what the program that failed printed. `did not end within the 600 seconds` means that a build took too long, as on a machine that is busy: run the entry again by itself. The files are in the project's `Intermediate/Scripts/` below `Build/<configure preset>/TestOutput/ScriptSession/` for the session, and below `GameModuleCompile/` beside it for the test case, until the next run: `Configure.log`; `Build.log`, the build in UTF-8; and with Visual Studio `BuildOutput.log`, the same in the code page of the console, and the only one where MSBuild did not begin. `is not there: build the engine` means that only a part of the build was built: build the whole build. |
| An `MSBuild.exe`, `cl.exe`, `cmake.exe` or `WhiteWolfEditor.exe` still runs after a run of the tests was stopped | On Windows the build that a test started ends with the test's program, so look first whose it is: another build may be running. The editor of `WhiteWolfEditor.BuildsScripts` may itself go on after a stopped run, and ends once it has answered the messages that it was given. End only what you started, by its process id, and never `mspdbsrv.exe`, through which the compilers of other builds may write. |
| doctest fails to compile with `use of undefined type 'std::basic_ostream'` (MSVC) | A `CHECK` compares a type that doctest prints with `operator<<`, such as `std::string_view`, and the test file does not include `<ostream>`. Include it. |
| An error of the form `Header.h(12): error: ...` from the step "Generating reflection code" | `WhiteWolfHeaderTool` rejected a `WCLASS()`, `WPROPERTY()` or `WFUNCTION()` declaration. The message says what to change; the rules are in "Objects and garbage collection" in `AGENTS.md`. |
| A compile error inside `<Module>.generated.cpp` | A reflected member has a type that cannot be reflected, or the header of a class from another module is not included. Fix the declaration in the header; never edit the generated file. |
| Renderer tests fail with "Vulkan is not installed" or "no graphics card on this machine can be used" | The machine has no Vulkan 1.3. Install a graphics driver, or a software implementation: on Linux `sudo apt-get install libvulkan1 mesa-vulkan-drivers` (Lavapipe). |
| `Detected memory leaks!` only when a test uses the render device | A `thread_local` object with a destructor exists in the test executable or the engine. Graphics drivers start threads that never exit cleanly, and each gets its own copy that is never destroyed. Remove the `thread_local`; see D-026. |
| A test fails with `a render device already exists, and only one can exist at a time` | The test created a render device beside an editor that has opened its own, or opened the editor's while it had one of its own. Draw through the editor's: `OpenValidatedGraphics(Editor)` (`Editor/Tests/TestEditorGraphics.h`) opens it and returns it (D-085). |
| `CodeStyle.ClangFormat` fails | Run `cmake -P Tools/Format.cmake`, review the changes, rebuild. |
| A sanitizer report under `linux-sanitize` | A real memory, leak or undefined-behaviour bug. Fix it; never suppress it. |
| A LeakSanitizer report whose stack frames are in `(<unknown module>)` | The memory was allocated by a shared library that had been unloaded by the time the report was written, which hides the library's name and makes its memory look leaked. Do not unload such a library while the process goes on; this is why Vulkan stays loaded (D-044). The annotations of the failed CI job show the first frames of each stack. |
| `RendererTestSceneTests.cpp` fails with a difference from the reference image | Open `Build/<preset>/TestOutput/RendererTestScene.png` and compare it with `Engine/Tests/Rendering/ReferenceImages/RendererTestScene.png`. Fix the renderer if the new picture is wrong. Only if the change was meant to alter the picture, copy the new one over the reference and commit both together. |
| `EditorUiTests.cpp` fails with a difference from the reference image | The same for the editor: `Build/<preset>/TestOutput/EditorDefaultLayout.png` against `Editor/Tests/Ui/ReferenceImages/EditorDefaultLayout.png`. A panel that was added, moved or restyled is meant to alter the picture; anything else is a regression of the layout. |
| A fatal error that begins `Assertion failed:` and ends with `An assertion of Dear ImGui failed` | The editor's user interface used the library wrongly: a window, menu or tree row that was begun and not ended, or the other way round. The message names the library's file and line; the mistake is in `Editor/Private/Ui`. |
| A test fails with `no plugin named TestPluginBase is available`, `the test libraries are not built`, or the tests of `FProcess` that start the program with `there is no such file` | The plugins and libraries that the tests load, or the program that they start, were not built: only a part of the build was. Build `EngineTests`, which depends on all of them, or `EditorTests`, which depends on the plugins, the program and the game modules, or the whole build, not a single library. |
| `EngineTests --no-skip` fails in `The classes of a plugin's library loaded without the manager...` | That test needs a process that has loaded no test plugin's library, and the test that leaks memory on purpose needs one of its own too: each runs by itself through its CTest entry (`ctest --preset windows-debug -R EngineTests.`). `EditorTests` has two such tests, one that runs the compiler and one that leaves scripts loaded. Never run all tests with `--no-skip`. |
| A test fails with `cannot load the library` | A plugin of the tests, or a library it needs, is missing or was built for another configuration. Build the test executable again; never copy a library beside it by hand. |
| CTest reports a test as `Timeout` after 2700 seconds | The test hung. A test that loads a plugin can hang while the system loads the library, if code that runs then, such as the registration of a class, loads a library or waits for a thread. Run the test executable by itself with `--test-case` to find the case, and fix the code; do not raise the timeout. |
| Stale or confusing build state | Delete `Build/<configure preset>/` and run the workflow preset again. |

## 5. Report honestly

State exactly which presets you ran and their results. If MSVC was not available, say that the change is unverified on the product toolchain until the Windows CI job passes.
