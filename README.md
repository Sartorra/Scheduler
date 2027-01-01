# Scheduler

An app for scheduling out your day, on Windows and Android.
It is written in C++20 with a [Slint](https://slint.dev) user interface, and syncs your schedule through a server.

## Features

- A day-by-day agenda, with a calendar that marks the days that have events.
- Adding events with a title, location or link, date, start and end time, and time zone (your system's unless you pick another).
  Narrow windows and phones get a full screen for it; wider windows have the same form in a sidebar.
- All-day events, which stay on their date in every time zone.
- Pushing an event back to the next day or a chosen date, with a count on the event and an optional limit set when it is added.
  Moving it to a later day by editing counts too.
- Reminder notifications, even when the app is closed: at the start of an event, or 10 minutes (the default), 1 hour or 1 day before, or off.
  They cover the next 30 days. On Android, changes made on another device are picked up every so often while the app is closed
  (see Background Sync); on Windows, the next time the app is open.
  No reminder is sent if its time had already passed when the app learned of the event.
- Editing and deleting events. If an event changed on the server in the meantime, you are asked to reload it instead of overwriting it.
- Accounts with registration and sign-in, and an optional "Keep me signed in", which signs in again when the login expires.
- Encryption of event text on your device, protected by your password and, unless you go without one, a PIN.
  A PIN can be added later in Settings.
- A list of the devices signed in to your account, under **Active Sessions** in Settings, where you can log out any one of them or all of them.
- A message when your session has expired or was logged out from another device, once the app notices. It signs you out.
- A Settings screen, behind the cog wheel: Sync now, the PIN, signing out, and switches, on a page for each category.
  Sync now, the PIN, Active Sessions, Auto Sync, Background Sync, Sync Settings and signing out are on the **Account** page.
  The cog is there when signed out too; the **Account** page then only offers **Sign In**.
  - **Auto Sync** (on by default) checks the server when the app opens, when you change day, and every 15 minutes while it runs.
    Off, you see the copy saved on the device until you tap Sync now; your own changes are still synced.
  - **Reminders** (on by default) sends reminder notifications. Off cancels the pending ones and hides the reminder choice.
  - **Push Back** (on by default) shows the push back buttons, counts and limits. Off, events can be moved to any day by editing, and those moves aren't counted.
  - **Background Sync** (Android only, on by default) updates reminders while the app is closed,
    about every 15 minutes, 30 minutes or 1 hour (the default), as picked under **Background Sync Interval**.
    It is shown only while Auto Sync and Reminders are on, and the interval only while Background Sync is.
    It also needs "Keep me signed in" and, to read events, the key remembered on the device.
    Android may delay it, and force-stopping the app stops it until you next open it.
  - **Sync Settings** (off by default) shares these settings with your other devices, through a server that supports it.
- On Android, the back gesture or button closes the screen or dialog that is open.
- A layout that adapts to narrow and wide windows, and follows the system's light or dark setting.
  Android 12 and later also uses the system colors.
  On phones and narrow windows, dialogs and panels fill the screen.

The completion checkbox on an event is not saved yet.

## Privacy and security

- Event titles, locations and other event text are encrypted before they leave your device.
  Event start and end times are **not** encrypted, so the server can see when your events are.
- Your password is not sent to the server. The app sends a login secret derived from it.
- The encryption key is made from your password and a PIN of at least 6 digits.
  The PIN is never stored or checked: **if you lose it, your events cannot be recovered**, and a wrong PIN shows them garbled.
- You can continue without a PIN. The key is then made from your password alone, so anyone who works out your password can read your events.
  Your password is never sent, but whoever gets hold of the login secret the app sends instead can guess passwords against it, so use a strong one.
  A 6-digit PIN adds only limited protection against such a person, because every PIN can be tried.
  A PIN cannot be removed once your events use it.
- If you stay signed in, the session token and the login secret are saved to a file on your device.
  The login secret signs you in again when the token expires, so it works like your password until you sign out.
  A device that is offline or closed until after its token expired signs in again even if you revoked that session meanwhile.
  With "Remember on this device", the encryption key is saved too.
  Windows encrypts the saved key and login secret for your user account; Android encrypts them with a key in the Android Keystore.
- Reminders show the event's title, so the titles of upcoming events are kept on your device outside the app's encryption:
  by the notification system on Windows, and in the app's private storage and alarms on Android.
  An event whose text can't be decrypted shows as "Upcoming event". Signing out cancels the reminders.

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
build\Release\scheduler.exe
```

The first build takes a while, because the dependencies are compiled from source.

A Release build connects to `https://sartorra.ca/scheduler`.
A Debug build expects a development server at `http://127.0.0.1:8080`.

### Android

You also need [Android Studio](https://developer.android.com/studio) with the SDK, NDK and CMake, [Gradle](https://gradle.org/install/), and the Rust Android targets:

```sh
rustup target add aarch64-linux-android x86_64-linux-android
```

Build with JDK 21, by pointing `JAVA_HOME` at it.
Release builds fail on JDK 25, which recent versions of Android Studio bundle.

Set `ANDROID_HOME` and `ANDROID_NDK_ROOT`, connect a device or start an emulator, then run:

```sh
cd android
gradle installRelease
```

To build the APK without installing it, which needs no device or emulator, run `gradle assembleRelease` instead.
The APK is written to `android/build/outputs/apk/release/Scheduler-release.apk`.

The APK is signed with the debug key, so it is for your own devices only.

## Server

The app talks to a schedule sync server, which is not part of this repository.
Its API is described in [docs/API.md](docs/API.md).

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
