# Scheduler

An app for scheduling out your day, on Windows and Android.
It is written in C++20 with a [Slint](https://slint.dev) user interface, and syncs your schedule through a server.

## Features

- A day-by-day agenda, with a calendar that marks the days that have events.
- Quick Add for new events, with a date, start and end time, and location or link.
- Pushing an event back to the next day or a chosen date, with a count on the event and an optional limit set when it is added.
  Moving it to a later day by editing counts too.
- Editing and deleting events. If an event changed on the server in the meantime, you are asked to reload it instead of overwriting it.
- Accounts with registration and sign-in, and an optional "Keep me signed in".
- Encryption of event text on your device, protected by your password and a PIN.
- A layout that adapts to narrow and wide windows, and follows the system's light or dark setting.
  Android 12 and later also uses the system colors.

The completion checkbox on an event is not saved yet.

## Privacy and security

- Event titles, locations and other event text are encrypted before they leave your device.
  Event start and end times are **not** encrypted, so the server can see when your events are.
- Your password is not sent to the server. The app sends a login secret derived from it.
- The encryption key is made from your password and a PIN of at least 6 digits.
  The PIN is never stored or checked: **if you lose it, your events cannot be recovered**, and a wrong PIN shows them garbled.
- If you stay signed in, the session token is saved to a file on your device.
  With "Remember on this device", the encryption key is saved too.
  Windows encrypts the saved key for your user account; Android keeps it in the app's private storage.

The app has not had an independent security audit.

## Building

You need:

- [CMake](https://cmake.org/download/) 3.21 or newer
- A C++20 compiler
- [Rust](https://www.rust-lang.org/learn/get-started), unless you have a [Slint binary package](https://slint.dev/docs/cpp/cmake.html#install-binary-packages) installed
- Git and a network connection, to download the dependencies on the first build

### Windows

With Visual Studio:

```sh
cmake -B build
cmake --build build --config Release
build\Release\my_application.exe
```

The first build takes a while, because the dependencies are compiled from source.

A Release build connects to `https://sartorra.ca/scheduler`.
A Debug build expects a development server at `http://127.0.0.1:8080`.

### Android

You also need [Android Studio](https://developer.android.com/studio) with the SDK, NDK and CMake, [Gradle](https://gradle.org/install/), and the Rust Android targets:

```sh
rustup target add aarch64-linux-android x86_64-linux-android
```

Set `ANDROID_HOME` and `ANDROID_NDK_ROOT`, connect a device or start an emulator, then run:

```sh
cd android
gradle installRelease
```

The APK is signed with the debug key, so it is for your own devices only.

## Server

The app talks to a schedule sync server, which is not part of this repository.
Its API is described in [docs/HTTPAPI.md](docs/HTTPAPI.md).

## Built with

[Slint](https://slint.dev), [libcurl](https://curl.se/libcurl/), [Monocypher](https://monocypher.org/), [JSON for Modern C++](https://github.com/nlohmann/json), and [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) on Android.

## Responsible AI disclosure

AI coding assistants, including Anthropic's Claude, were used in developing this project.
This README was written with Claude.

- AI-generated code and text can be wrong, incomplete or insecure, even when it looks convincing.
  This matters most for the encryption and account handling.
- The maintainer is responsible for what is in this repository, whether or not AI helped write it.
- The app itself has no AI features, and does not send your data to any AI service.

If you find a problem, please [open an issue](https://github.com/Sartorra/Scheduler/issues).

## License

See [LICENSE](LICENSE).
