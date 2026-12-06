# Ignition on Android

The Android host is `src/platform/android.c`, on the NDK: a
NativeActivity through `android_native_app_glue`, an EGL OpenGL ES 3.0
context, keys, gamepads and touch from the input queue, and AAudio. Its
only Java code is `java/.../IgnitionActivity.java`, the NativeActivity
with the import of the game's files (below). It needs Android 8.0 (API 26) or later and OpenGL
ES 3.0. The default APK includes 32-bit ARM (`armeabi-v7a`), 64-bit ARM
(`arm64-v8a`) and x86_64 native libraries. The 32-bit ARM build also
supports devices with a 64-bit processor but a 32-bit Android userspace.

## Build

`build.sh` uses the SDK's command-line tools directly; there is no
Gradle project. You need:

- the Android SDK, with `ANDROID_HOME` (or `ANDROID_SDK_ROOT`) set to it;
- in the SDK: an NDK, build-tools 35 or later and the `android-34`
  platform, for example
  `sdkmanager "ndk;27.2.12479018" "build-tools;35.0.0" "platforms;android-34"`;
- a JDK (17 or later, for `javac`, `apksigner` and `keytool`), CMake, Ninja and
  Python 3 (which draws the icon).

```sh
make android            # build-android/ignition.apk
make android-install    # adb install
make android-clean
```

To build only one ABI, set `ABIS`, for example:

```sh
ABIS=armeabi-v7a make android
```

The APK architecture check runs without a device:

```sh
python3 -m unittest discover -s tests -p test_android_apk.py -v
```

Run it after a default build; it checks that all three native libraries
are present and have the expected ELF architecture.

The version comes from the `VERSION` file, or from the argument to
`build.sh`. It sets `versionName` and `versionCode`: 0.1.0 is code 100.

### Signing

Set `ANDROID_KEYSTORE`, `ANDROID_KEYSTORE_PASS` and `ANDROID_KEY_ALIAS` to
sign with your release key. Without them, `build.sh` makes a debug key in
`build-android/`. An APK signed with the debug key installs, but cannot
update an APK signed with a different key.

## Game data

### Import

Put your own copy of the game in any folder on the device, an SD card
or a USB stick, and start the app. Without the game it asks for the
folder: choose **CHOOSE FOLDER**, open the folder that holds the game,
then **USE THIS FOLDER** and **Allow**. The folder can hold any of the
forms below. The app checks it, copies the files into its own folder,
leaving out what the port does not read (`DOSBOX/`, `.exe`, `.dll` and
`.pdf` files, and `game.gog` beside the unpacked files), and starts the
game. The copy takes the space a second time; delete the folder you
picked once the game runs.

Android does not let an app pick `Download` itself or the top of the
storage; put the game in a folder inside them.

### Copy by hand

Start the app once, so that its folder exists, and choose **QUIT**.
Then copy your own copy of the game into

```
Android/data/io.github.xesf.ignition/files/
```

over USB from a computer, or with adb. The game reads its files from
that folder, and takes them in any of these forms:

- The game as installed: the GOG or Steam release, or the CD's files,
  copied as they are (`BALTAZAR/`, `CARS/`, `LEVELS/` and the rest).
  They are used where they are.
- A `disc/` folder holding the CD's files.
- The disc image: the `.cue` file and its `.bin` files. At the next
  start, the game copies the files out of the image into `disc/` in the
  same folder.

For example, with adb, from the folder of a GOG or Steam install:

```sh
adb push . /sdcard/Android/data/io.github.xesf.ignition/files/
```

or from a disc image's folder:

```sh
adb push *.cue *.bin /sdcard/Android/data/io.github.xesf.ignition/files/
```

On Android 11 and later many file managers cannot open `Android/data`;
a computer over USB or adb can, or use the import above. A device
without Android's file browser (some TVs) skips the import and says
where to copy the files.

## Controls

Touch the screen once, and an on-screen pad shows: a d-pad on the left,
A, B, X and Y on the right, Select and Start at the top. The buttons do
what a gamepad's do (see [../linux/README.md](../linux/README.md#controls)).
Gamepads and keyboards also work. The Back button is Escape.
