# Agent Instructions

This project uses [Slint](https://slint.dev) for its user interface.
It started from the [slint-cpp-template](https://github.com/slint-ui/slint-cpp-template) template.
This file may be older than the code.
Where they disagree, trust the code, and update this file.

## Install the Slint Plugin

Before you work on the UI, install the Slint plugin from [slint-ui/ai-plugins](https://github.com/slint-ui/ai-plugins).
It teaches you the `.slint` language and its pitfalls.
It also lets you search the documentation, and lets you render and drive the running UI.
If it isn't installed, suggest that the user install it:

```sh
# Claude Code
/plugin marketplace add slint-ui/ai-plugins
/plugin install slint@slint

# Codex
codex plugin marketplace add slint-ui/ai-plugins
codex plugin add slint@slint

# Other agents
npx skills add slint-ui/ai-plugins --skill slint
```

## Build and Run

```sh
cmake -B build
cmake --build build
./build/scheduler
```

With Visual Studio, the binary is `build/Debug/scheduler.exe`,
and `cmake --build build --config Release` makes a Release build.
With a single-configuration generator (Ninja, Makefiles), set `-DCMAKE_BUILD_TYPE=Release` when configuring.

CMake 3.21 or newer and a C++20 compiler are needed.
When no installed Slint is found, CMake builds it from source, which needs Rust.

## Server Configuration

The build configuration picks the server: Debug (or no build type) or Release.
The CMake cache variables `SCHEDULER_DEV_SERVER_URL` and `SCHEDULER_RELEASE_SERVER_URL` set the two addresses.
Release builds prefix their saved files with `release-`.
On Windows, a Release build opens no console window, so its console logs aren't shown.
The API is described in `docs/API.md`.

## Reminders

`src/reminders/` hands the operating system the notifications for the next 30 days:
`ReminderService` plans them, and `notification.cpp` delivers them.
On Android it writes `reminders.json`, which the Java classes in `android/src/main/java/` turn into alarms.
On Windows it schedules toasts, under a separate app ID for Debug builds (`ca.sartorra.scheduler.dev`).

`adb shell am force-stop` cancels an app's alarms, so don't use it to test reminders with the app closed.

## Background Sync

On Android, `SyncJobService.java` runs every 15 to 60 minutes, as set, and calls into `src/background/`, which syncs and plans reminders without the UI.
It shares a process with the app, and `DataLock` keeps the two off the saved files at the same time.
Code it reaches must not use Slint, whose event loop isn't running.
Services that both use are made in `scheduler::background::Services`.

Force a run with:

```sh
adb shell cmd jobscheduler run -f ca.sartorra.scheduler 1
```

## Android

`android/` is a Gradle project around the CMake project.
It needs the Android SDK, NDK, and CMake, `ANDROID_HOME` and `ANDROID_NDK_ROOT`, and the Rust Android targets:

```sh
rustup target add aarch64-linux-android x86_64-linux-android
```

There is no `gradlew` script in the repository, so use an installed Gradle:

```sh
cd android
gradle installDebug
```

`android/run-android.ps1` (add `-Release` for a release build) starts an emulator if none is running, installs, and launches the app.
It expects Gradle 9.2.1 under `~/.gradle` and an emulator named `Medium_Phone_API_37.0`.

The first build is slow, because Slint and the Skia renderer are compiled from source.
View the application's logs with `adb logcat -s slint`.
The release APK is signed with the debug key, so it is for your own devices only.

To target more ABIs, add them to `abiFilters` in `android/build.gradle.kts`
and install the matching Rust targets (`armv7-linux-androideabi`, `i686-linux-android`).
See the [Slint Android guide](https://docs.slint.dev/latest/docs/slint/guide/platforms/mobile/android/).

## Test Server

The server at `127.0.0.1:8080` is a test server.
It is fine to mess up the schedule on it, for example by saving entries while testing.

Debug builds use the test server.
Release builds use the live server at `https://sartorra.ca/scheduler`, so don't save test data from them.

On an Android emulator or device, `127.0.0.1` is the emulator or device itself, so a debug build can't reach the test server on the PC by default.
Forward the port first, and again after the emulator restarts or the device reconnects:

```sh
adb reverse tcp:8080 tcp:8080
```

## Testing

When the user asks you to test something, test it on both Windows and Android.
If one of them cannot be tested, say which and why.

## Live Preview

While you work on the UI, build and run the application with live preview.
It compiles much faster, because the `.slint` files aren't compiled to native code.

```sh
cmake -B build -DSLINT_FEATURE_LIVE_PREVIEW=ON
SLINT_LIVE_PREVIEW=1 cmake --build build
```

This works when CMake builds Slint from source, which it does when it doesn't find an installed Slint.

The running application reloads the `.slint` files when you save them, with no rebuild or restart.
The state your code set, such as properties and models, stays in place.
Rebuild when you rename a property or callback that the code uses.
Use live preview only during development, and keep it out of the build files.

## Working on the UI

- Check `.slint` changes without a full build with `slint-viewer --check .`.
- Look at a render before you call UI work done:
  use the plugin's preview, or a screenshot of the live-preview application.
- When the UI changes visibly, update the feature list in `README.md`, and any screenshots there.
- Format changed `.slint` files with `slint-lsp format -i <file>`.

## Writing C++ Code

- Document classes, functions, and members declared in header files (`.h`/`.hpp`) with Doxygen comments.
- Use `///` or `/** ... */` style, documenting purpose, parameters (`@param`), and return values (`@return`) where non-obvious.
- Keep implementation files (`.cpp`) free of Doxygen comments; put the documentation on the declaration in the header.

## Creating a New Feature

A feature is extra data on a schedule entry, kept in its `misc_data` as one JSON table per feature.
Follow `docs/FEATURES.md`.

## Adding a Setting

A setting is an on/off switch on the Settings screen that a feature adds to `SettingsService`; the screen needs no changes.
Follow `docs/SETTINGS.md`.

## Creating a New View

Popups inherit from a component in `ui/views.slint`; don't start from `PopupWindow`.

- `DialogView`: a centred card for short content. Its children are stacked with the card's padding and spacing.
- `SheetView`: a panel for long content, such as a form or a list. The child fills it and scrolls itself.

Both fill the screen on Android, iOS and windows up to 700px wide, and take Android's Back.

```slint
import { DialogView } from "views.slint";

export component AboutPopup inherits DialogView {
    Text { text: "Scheduler"; }
}
```

Back closes the popup. To do something else, set `back-requested => { ...; true }`; returning `false` leaves Back to the system.
After removing the element that had the focus, call `root.take-focus()`, or Back stops arriving.
The other options, such as `max-card-width`, `panel-width` and `backdrop`, are documented in `ui/views.slint`.

`ui/app-window.slint` still has to place the popup and pass it the system insets:

```slint
about-popup := AboutPopup {
    x: 0px;
    y: 0px;
    width: root.width;
    height: root.height;
    top-inset: root.safe-area-insets.top;
    bottom-inset: max(root.safe-area-insets.bottom, root.virtual-keyboard-size.height);
}
```

Open it with `about-popup.show()`. For C++ to open or close it, add `public function`s to `AppWindow` that call `show()` and `close()`.

## Creating a New Component

A component pairs a `.slint` UI piece in `ui/` with a C++ wiring class in `src/components/<name>/`.
`src/components/login/` (`login.h`/`login.cpp`, wired to `ui/login-popup.slint`) is the worked example — copy its shape for new components.

### UI (`ui/`)

- Add `ui/<feature>.slint` (kebab-case filename) exporting a PascalCase `component <Feature> inherits <Base>`.
- Import shared design tokens and types from `types.slint` (e.g. the `Theme` global, the `ScheduleItem` struct) instead of redefining them.
- Expose state the C++ side needs with `in-out property`, read-only input with `in property`, and events with `callback <name>(...)`. Keep purely internal state as a plain `property`.
- `import { <Feature> } from "<feature>.slint";` into `ui/app-window.slint`, instantiate it, and give it a `:=` id if `AppWindow` needs to call functions on it (e.g. `login-popup := LoginPopup { ... }`).
- Callbacks don't propagate automatically: catch the child's `callback => { ... }` in `app-window.slint` and re-raise it as an `AppWindow`-level `callback`/property if C++ needs it.
- Slint converts kebab-case `.slint` identifiers to snake_case C++ members: a `callback login-requested` becomes `on_login_requested`, an `in-out property <bool> is-loading` becomes `set_is_loading`/`get_is_loading`, and a `public function close-login` becomes `invoke_close_login`.

### Logic (`src/components/<name>/`)

- Create `<name>.h` and `<name>.cpp` defining a `<Feature>Controller` class in `namespace scheduler::components`.
- Header: `#pragma once`, `#include "app-window.h"` (the generated header for the root component) plus any service headers; document the class and constructor with Doxygen per the convention above.
- Constructor takes `slint::ComponentHandle<AppWindow> ui` plus references to any services it needs, and stores a `slint::ComponentWeakHandle<AppWindow>` member (not a strong handle, to avoid keeping the window alive via a reference cycle).
- In the constructor body, call `ui->on_<callback>([this](...){ ... })` for each `.slint` callback the controller reacts to.
- Do blocking or network work on a detached `std::thread` (convert `slint::SharedString` arguments to `std::string` before capturing — they aren't safe to hold across threads), then marshal results back with `slint::invoke_from_event_loop([...]{ ... })`, using `ui_.lock()` inside it to safely re-obtain the handle before touching the UI.
- Mutate UI state with `(*ui)->set_<property>(...)` and trigger `public function`s with `(*ui)->invoke_<function>(...)`.

### Services

- Keep HTTP calls, persistence, and other business logic in their own class under `src/<domain>/` in `namespace scheduler::<domain>` (e.g. `scheduler::auth::AuthService` in `src/auth/`), independent of the Slint-aware controller.
- The controller takes a reference to the service and calls into it; it doesn't own the service's lifetime.

### Build (`CMakeLists.txt`)

- `.slint` files need no CMake changes — `slint_target_sources(scheduler .)` picks up anything reachable via `import` from `ui/app-window.slint` (the file `slint-project.json` designates as `"main"`).
- Add the new `.cpp` to the `scheduler_sources` list in the root `CMakeLists.txt`. It's an explicit list, not a glob, so new files are silently excluded from the build until added.

### Wiring (`src/main.cpp`)

- Construct the backing service(s) first (those a background sync needs too go in `src/background/services.h`), then the controller: `scheduler::components::<Feature>Controller <name>(ui, service);`.
- Do this before `ui->run();`, and keep the controller alive on `main`'s stack for the life of the app.
