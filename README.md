# White Wolf Engine

A simple, production-grade 3D game engine for Windows, written in C++20.

"Simple" means a small, focused feature set done properly. The full specification is in [`WhiteWolfEngine.md`](WhiteWolfEngine.md).

## Status

The engine is built in the milestones defined by the specification. Each one must build, pass every test and be committed before the next starts.

| # | Milestone | Status |
| --- | --- | --- |
| 1 | Repository, CMake build, test framework, `AGENTS.md`, code style tooling, first push to GitHub | Complete |
| 2 | Core: logging, math, window, input, reflection, `WObject` garbage collection, ECS, scene serialization | Complete |
| 3 | Renderer: Vulkan via NVRHI, camera-relative rendering, reversed-Z, glTF, PBR, HDR, screenshot tests | Complete |
| 4 | Renderer: image-based lighting, soft shadows, SSAO | Complete |
| 5 | Editor: viewport, hierarchy, property panels, gizmo, command system, agent interface | In progress. Done: the `Editor` module with the command system (named commands with typed arguments and structured results) and the commands for scenes, entities, components and reflected properties; undo and redo of every change to the scene; the agent interface, a Model Context Protocol server in the editor's executable; assets that scenes refer to by path, so that a scene with imported models can be saved; a game project with a content directory, and commands that import assets into it and place models in the scene; the selection of entities, and the camera and view mode of the viewport; the editor's window, with a menu bar, the viewport and the outliner in a layout of dockable panels; in the outliner, entities are selected, created, renamed, copied, deleted and dragged onto one another; in the Details panel, the name, the transform and the components of the selected entity are changed, with a widget for every type of property, a list of the project's assets to choose a mesh, a material, a picture or an environment from, and components are added and removed; materials are made as files of the project (File > New Material), changed in the Details panel below the component that uses them, and saved with Ctrl+S, and an agent does the same with commands; the viewport's camera is steered with the mouse and the keyboard as in Unreal, and a click in the viewport selects what is seen there, which then has an orange line around it and a gizmo on it, whose handles are dragged to move, turn and size it, in steps if wanted, or a copy of it with Alt held; a toolbar over the viewport, and the keys W, E, R and Space, set what the gizmo does, and the toolbar also how fast the camera flies and how the scene is shaded; a cube, a sphere and a plane are built into the engine, and the toolbar adds them and the lights to the scene; scenes are saved and opened from the File menu; projects are made and opened in the editor's window, which asks for one when it starts and remembers the ones that were opened last; the editor keeps what it and the engine log, with the reason of every command that failed, and a command reads it, as the user does in the Output Log below the viewport; an agent plays the game in a copy of the scene, frame by frame, and the scene is as it was when the game stops, and takes pictures of what the viewport's camera sees, and of an asset by itself: a picture or an environment, or a material, a mesh or a model lit on a stage of its own. In the window, the game is played with Play, Pause, Stop and Step Frame in the toolbar, or Alt+P and Escape, in real time. The Content Browser below the viewport shows the folders of the project and what the engine has built in, with a picture on the tile of each picture, environment, material and mesh, goes into a folder, opens a model to show its meshes and materials and opens a scene with a double click, searches the project and narrows it to kinds of assets, imports files, also dropped on it from Explorer, and makes folders and materials in it, and an agent lists and makes the same folders. Its tiles are dragged onto the viewport: a model, a mesh or a shape is put down where it is let go of, standing on what is there or on the ground, and selected, a material is given to the mesh it is let go of on, and an environment lights the scene; an agent does the same with `Asset.Place` and `Object.SetProperty`. The status bar at the bottom of the window shows the newest warning or error, a click on it the Output Log, and how far files dropped on the browser have got in being imported, and its pictures in being drawn. An eye at the end of each row of the outliner hides its entity, with what is below it, in the viewport, which an agent does with `Viewport.SetHidden`, and a game shows everything. Besides lit, unlit and by its ambient occlusion, the viewport shows the scene as the edges of its triangles (Wireframe) and by the shadow map of the sun that reaches each surface (Shadow Cascades). Ctrl+C copies the selected entities to the clipboard, as text, and Ctrl+V pastes them, into the same scene, another scene or another editor; an agent does the same with `Entity.Copy` and `Entity.Paste`, and the text fields copy to and paste from the same clipboard. The editor remembers how its panels were left, where each is docked or floats, how large it is, which tab is in front and which panels are open, and starts with them like that; Window > Load Default Layout puts them back as they first were. Ctrl+Space brings up the Content Drawer, a second view of the project's content across the bottom of the window, over the panels and with the keyboard in its search field, which is gone again once something is done elsewhere. A double click on a picture, an environment, a material or a mesh opens its editor in a tab of its own beside the viewport's, with a picture of it and, for a material, its values, which are changed and saved there for a material that is a file of its own. Still to do: a green CI run |
| 6 | Plugin system, ChronoPhysics plugin, audio components | In progress. Done: plugins, each a library of its own with a descriptor (`<Name>.wwplugin`) that names the plugins it depends on, built by `ww_add_plugin`, found beside the engine and loaded once, what they depend on first, when they are activated; the classes of a plugin that is not active are not found or offered; a project's file names the plugins that it enables, which are the active ones while it is open, and which `Plugin.List`, `Plugin.Enable` and `Plugin.Disable` list and change, the scene then loaded again with the classes that there are; WAV and FLAC files are sounds, assets that scenes refer to by path and that the editor imports, shows by their waveforms and offers for a property. The components of physics, a rigid body that is static, dynamic or kinematic, and box, sphere, capsule and mesh colliders, are saved, copied and edited like any other component, with the interface that a physics plugin implements and the rule that finds it among the active plugins; a game makes their bodies and steps them after the ticks with the backend that it is given, the editor's with that of the active plugins, and warns once without one, as no plugin has a backend yet. The ChronoPhysics plugin, whose build downloads and builds Project Chrono, sets a Chrono system up and steps it; it simulates nothing of a scene yet. A plugin adds classes and nothing else: asset importers, editor commands and panels from plugins wait for milestone 10 |
| 7 | C++ scripting module with hot reload, prefabs, full test scene | Not started |
| 8 | Game export, and the Tetris acceptance test through the agent interface | Not started |
| 9 | Blueprint visual scripting, and Tetris rebuilt with Blueprints only | Not started |
| 10 | ChronoVehicle plugin | Not started |

What exists today: the build system, the `Engine` module (`WhiteWolfEngine.dll`) with versioning (`FVersion`, `FEngineVersion`), logging (`WW_LOG`, categories, console, file and in-memory sinks) assertions (`WW_CHECK`), math types (`FVector`, `FQuat`, `FTransform`) the object system (`WObject`, `WClass`, `NewObject`, `TObjectPtr`, `TWeakObjectPtr`, garbage collection), JSON reading and writing (`FJsonValue`) and reflection (`WCLASS()`, `WPROPERTY()`, `WFUNCTION()`, with `WhiteWolfHeaderTool` generating the registration code), scenes (`WScene`, `WEntity`, `WComponent`) that are saved and loaded as JSON text (`FSceneSerializer`) and that play in frames of a fixed length, in which their components begin play, tick and end play, in a play session that keeps a scene alive, plays it as time passes, pauses it and ends it (`FPlaySession`), windows and input (`FPlatform`, `FWindow`, `FInputState`, with a headless mode for unattended runs), the renderer (`FRenderDevice`, `FSceneRenderer`: Vulkan through NVRHI, camera-relative rendering with reversed depth, glTF import, assets that scenes refer to by path (`FAssetManager`), physically based materials, which can be files of their own (`FMaterialSerializer`), and lights in high dynamic range, image-based lighting from HDRIs, soft cascaded shadows and screen-space ambient occlusion, drawn without a window and compared with a reference image, and shown in a window through a swap chain, `FSwapChain`), sounds decoded from WAV and FLAC files (`WSound`), the `Editor` module (`FEditor`, `FCommandRegistry`: the editor's commands for scenes, entities, components and properties, which tests and agents give without a window; a game that the editor plays in a copy of the scene being edited, and that gives the scene back untouched when it stops; `FEditorUi`: the editor's user interface, which gives the same commands), plugins (`FPluginManager`, `FPluginDescriptor`: optional libraries of classes that are activated by name, and whose classes are hidden while they are not active), the ChronoPhysics plugin (`FChronoSystem`: a system of Project Chrono, set up and stepped as the engine needs it), the unit test harness, formatting tooling and continuous integration.

## Requirements

- Windows 10 or 11, x64
- Visual Studio 2022 (version 17.6 or later) or Visual Studio 2026, with the **Desktop development with C++** workload (provides MSVC, the Windows SDK and CMake)
- A graphics card with a Vulkan 1.3 driver, to run the renderer and its tests (building needs neither a graphics card nor the Vulkan SDK)
- Git, on the `PATH`
- Internet access for the first configure, which downloads the pinned third-party sources
- With the ChronoPhysics plugin, which is on by default, about 9 GB of disk for Project Chrono's build, and the repository in a directory whose path is at most about 100 characters long, because Chrono's build makes long paths below it

## Build and test

From a **Developer PowerShell for VS**, in the repository root:

```
cmake --workflow --preset windows-debug
```

That one command configures the project, builds it and runs every test. Use `windows-release` for an optimised build.

The first build also builds Project Chrono, the physics library of the ChronoPhysics plugin, once for each configuration: the first configure downloads it (568 MiB) and configures it, and the build builds its core library before the plugin. On a machine of 8 cores, with Chrono's build limited to 4 compiles at once as it is, that took 6 minutes to configure, 4 of them to download and unpack, and 11 to 17 minutes to build Chrono for each configuration; Chrono is not built again until what decides its build changes. `cmake --workflow --preset windows-no-plugins-debug` builds and tests with every plugin off, which downloads and builds nothing of Chrono.

To work in Visual Studio, open the solution in `Build/windows/` after the first configure: `WhiteWolfEngine.slnx` with Visual Studio 2026, `WhiteWolfEngine.sln` with Visual Studio 2022. Everything else (individual steps, running single tests, the Linux cross-check presets) is described in [`AGENTS.md`](AGENTS.md).

## Starting the editor

After a build, the editor is `Build\windows\Binaries\Release\WhiteWolfEditor.exe` (or `Debug`):

```
Build\windows\Binaries\Release\WhiteWolfEditor.exe
```

It opens its window and asks which project to work on: a game is made in a project, a directory with the game's assets and scenes. Choose one of the projects that were opened last, type where another is, or make one with New Project, which asks for a name and for the directory to put it in. Both windows are in the File menu too.

The window shows the scene being edited in the viewport and its entities in the outliner. Add, in the toolbar, puts a cube, a sphere, a plane or a light where the viewport's camera looks. Ctrl+S saves the materials that were changed and then the scene, asking for a file the first time, and Ctrl+O opens one of the project's scenes; both are in the File menu. File > New Material makes a material, a file of the project's own, which is chosen for a mesh with the button beside the Material of its Static Mesh Component, from the list of the project's materials; its colours, numbers and textures are then rows below the Material, changed as the component's own are, and Ctrl+S saves them. The Content Browser below the viewport shows the project's folders and files and what the engine has built in, a picture, an environment, a material and a mesh each with a picture of what it looks like: a double click goes into a folder, opens a model to show what it holds and opens a scene, the field above the tiles searches, Import copies a file from elsewhere into the folder that is shown, as dropping files from Explorer on a folder, or beside the tiles, does, and a right click on a folder makes a folder or a material in it. A double click on a picture, an environment, a material or a mesh opens it in a tab beside the viewport's, with a picture of it as large as the tab, and for a material its colours, numbers and textures, which for a material that is a file of its own are changed there as in the Details panel and saved with the tab's Save button; the tab is moved, floated and closed as a panel is, its dot says that the material is not saved yet, and it is not there when the editor starts again. Ctrl+Space brings a second such view up across the bottom of the window as the Content Drawer, wherever the Content Browser is docked and whether it is open or not, looking where it was last left, with the keyboard in its search field: type to find something and drag it into the viewport, and the drawer is gone again, as it is after Ctrl+Space, a click elsewhere, or Escape, twice while its search field is typed into. A right click in the outliner creates an entity; a click on its row, or on the thing itself in the viewport, selects one, and with Ctrl held adds it to what is selected or takes it out; what is selected has an orange line around it in the viewport. F2 renames it, Ctrl+D copies it, Delete deletes it, and dragging its row onto another makes it that entity's child. Ctrl+C puts what is selected on the clipboard and Ctrl+V pastes what is there, as often as wanted: beside its original in the scene that it was copied from, and where it was in the world in another scene, or in another editor. The eye at the end of its row hides it in the viewport while it is in the way, and a click on the eye again shows it; a game shows everything. A name that is too long for its row is shown whole while the mouse rests on the row. The Details panel below the outliner shows the entity that is selected: its name, where it is, and its components with everything they hold. A number is dragged, or typed after a click with Ctrl held; the arrow beside a value puts it back as it is in a new component; Add Component lists the components there are, and the button at the end of a component's heading removes it. The viewport is steered as in Unreal: hold the right mouse button to look around and fly with W, A, S, D, Q and E, at a speed that the mouse wheel changes; hold Alt and drag with the left button to go around what the camera looks at, or with the right button to move closer or away; drag with the middle button to move sideways and up; turn the wheel to move closer or away; and press F to bring what is selected into view. Ctrl+Z and Ctrl+Y undo and redo. A panel is dragged by its tab to another place, or away from the others to float over them, made larger and smaller by the edge between it and the next, and closed and opened in the Window menu; the editor starts with its panels as they were left, and Window > Load Default Layout puts them back as they first were. Play in the toolbar, or Alt+P, plays the game in a copy of the scene, which the viewport, the outliner and the Details panel then show and change; Pause and Step Frame pause it and play it a frame at a time, and Stop, or Escape, throws the copy away and shows the scene again exactly as it was. While a game plays, the scene cannot be saved, opened or undone. When something goes wrong, a command that fails or a file that cannot be read, the status bar at the bottom of the window says what, and a click on it shows the Output Log with all that was logged. The editor is being built (see the status above): what it cannot do with the mouse yet, an agent can do through its commands.

`WhiteWolfEditor --screenshot Editor.png` draws the same window without opening one and saves the picture, which needs no display. The picture is of the editor before a project is opened.

## Giving the editor commands from an AI agent

Everything the editor can do is a command, and `WhiteWolfEditor --mcp` offers every command as a tool to an agent: it is a [Model Context Protocol](https://modelcontextprotocol.io) server on its standard input and output. An agent's program starts it and needs no window. For a program that reads its servers from a `.mcp.json` file, such as Claude Code:

```json
{
  "mcpServers": {
    "white-wolf-editor": {
      "command": "Build/windows/Binaries/Release/WhiteWolfEditor.exe",
      "args": ["--mcp"]
    }
  }
}
```

The tool `Editor.ListCommands` describes all the others. A session usually begins with `Project.New` or `Project.Open`; `Asset.Import` then brings models, pictures, environments, materials and sounds into the project, `Asset.CreateMaterial` makes a new material there, whose path the `Material` of a mesh component takes, `Asset.GetProperties` reads the values of any asset, `Asset.SetProperty` changes those of a material that is a file of its own and `Asset.Save` writes it to its file, and `Asset.Place` puts a model, a mesh or an environment into the scene, at `Location`, and with `Normal` resting on the surface there. `Scene.Save` writes the scene to a file of the project, such as `Scenes/Level1.wwscene`, and names the materials whose changes are not saved yet, and `Scene.List` and `Scene.Open` find it again. Entities and components are referred to by the identifiers that `Scene.GetHierarchy` lists, and `Edit.Undo` undoes any change to the scene or to a material. `Play.Start` plays the game in a copy of the scene, which the other commands then read and change, `Play.Step` plays frames of a sixtieth of a second, and `Play.Stop` throws the copy away and shows the scene again as it was; in an agent's session the game goes on only through `Play.Step`, so the same commands always give the same game. `Viewport.Capture` returns a picture of what the viewport's camera sees, the game included, as an image that the agent can look at. `Plugin.List` names the plugins of the build, what each adds and which the project enables, and `Plugin.Enable` and `Plugin.Disable` change that in the project file; a component of a plugin that is not enabled is kept with its data, and is real again once the plugin is.

## Repository layout

| Path | Contents |
| --- | --- |
| `Engine/` | The core engine module, `WhiteWolfEngine.dll`: `Public/` headers, `Private/` sources, `Tests/` unit tests |
| `Editor/` | The editor module, `WhiteWolfEditorCore.dll`: the editor's commands, which need no window, and its user interface |
| `Plugins/` | The optional plugins, each a library of its own: `ChronoPhysics/`, physics on Project Chrono |
| `CMake/` | Build helpers: compiler settings, module declaration, pinned dependencies |
| `Tools/` | Development tools: the reflection header tool, the shader compiler, source formatting, git hooks |
| `docs/DECISIONS.md` | Every design and tooling decision, with its reasons |
| `AGENTS.md` | Build and test commands, code style, directory layout and the pre-commit review checklist |
| `.claude/skills/` | Step-by-step procedures for agents working on the engine |
| `.github/workflows/ci.yml` | Continuous integration |

## Third-party software

| Library | Version | Licence | Used for |
| --- | --- | --- | --- |
| [glm](https://github.com/g-truc/glm) | 1.0.3 | MIT | Vector, quaternion and matrix math |
| [GLFW](https://github.com/glfw/glfw) | 3.4 | zlib | Windows, keyboard and mouse input |
| [NVRHI](https://github.com/NVIDIA-RTX/NVRHI) | main, 2026-11-21 | MIT | Rendering hardware interface, with its Vulkan backend |
| [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) | 1.4.352 | Apache-2.0 OR MIT | The declarations of the Vulkan API |
| [stb](https://github.com/nothings/stb) | master, 2026-11-21 | Public domain or MIT | Reading PNG, JPEG and Radiance HDR images, writing PNG and Radiance HDR images |
| [cgltf](https://github.com/jkuhlmann/cgltf) | 1.15 | MIT | Reading glTF 2.0 files |
| [miniaudio](https://github.com/mackron/miniaudio) | 0.11.26 | Unlicense or MIT-0 | Decoding WAV and FLAC sounds |
| [Dear ImGui](https://github.com/ocornut/imgui) | 1.93.0, docking branch | MIT | Laying out the editor's user interface (not part of exported games) |
| [glslang](https://github.com/KhronosGroup/glslang) | 16.6.0 | BSD-3-Clause, Apache-2.0, MIT | Compiles shaders to SPIR-V during the build (not shipped) |
| [doctest](https://github.com/doctest/doctest) | 2.5.3 | MIT | Unit tests (not shipped) |
| [Project Chrono](https://github.com/projectchrono/chrono) | 10.0.0 | BSD-3-Clause; the parts compiled into its core: Bullet (zlib), GIMPACT (taken under its BSD option), ConvexDecomposition (BSD-style and MIT), HACD (BSD-3-Clause), HACDv2 (MIT and zlib), tinyobjloader (MIT), libstl (MIT) | Rigid body dynamics and collision, for the ChronoPhysics plugin only |
| [Eigen](https://gitlab.com/libeigen/eigen) | 5.0.1 | MPL-2.0 | The linear algebra Project Chrono is written on, for the ChronoPhysics plugin only |

Dependencies are downloaded at configure time, pinned to exact commits. See [`docs/DECISIONS.md`](docs/DECISIONS.md) for why each was chosen.

## Contributing

Read [`AGENTS.md`](AGENTS.md) first. It applies to people as well as agents: follow the code style, add tests with every feature, and run the pre-commit review checklist before each commit.
