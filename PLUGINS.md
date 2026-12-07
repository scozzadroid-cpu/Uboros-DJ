# Plugins (code that lives outside of this tree)

Some features must not be part of this project (private builds, services we do not
distribute). They are **plugins**: a separate folder with its own git repository, compiled
into the app only when the folder is given to CMake. This tree only has the generic
extension points below; a plugin never needs a change in the files of this tree, so both
can be developed at the same time (the plugin against `src/plugins/pluginhost.h`).

Without `-DUBOROS_PLUGINS_DIR` nothing of a plugin exists in the app: no source, no QML,
no Java, no define. The host itself costs nothing (an empty list, one QML singleton).

## Build

    cd ~/mixxx-android
    ./build.sh build-amidi                      # normal app, no plugin
    ./build.sh build-private -DUBOROS_PLUGINS_DIR=/path/to/your/plugin -DENABLE_SELF_UPDATE=OFF

Use a separate build folder per variant (they never invalidate each other). Several plugins:
`-DUBOROS_PLUGINS_DIR="/a;/b"`. `-DUBOROS_APPLICATION_ID=org.x.y` gives the APK another
applicationId (it installs next to the normal app; the plugin's `plugin.cmake` may set it).

## A plugin folder

    plugin.cmake          calls uboros_add_plugin() (cmake/UborosPlugins.cmake)
    src/*.cpp, *.h        C++ (compiled into mixxx-qml-lib, AUTOMOC on, `#include "moc_<file>.cpp"`)
    qml/*.qml             copied to assets/qml/Plugins/<name>/ (Android)
    assets/               merged into the assets root (Android), e.g. images/library/ic_library_<name>.svg:
                          the sidebar icon of a feature is images/library/ic_library_<iconName>.svg
    android/java/         extra Java sources of the APK (optional)
    android/plugin.gradle Gradle file applied to the APK: dependencies... (optional)

`uboros_add_plugin(NAME x SOURCES ... [LIBRARIES ...] [DEFINITIONS ...] [QML_DIR qml]
[ASSETS_DIR assets] [ANDROID_JAVA_DIR android/java] [ANDROID_GRADLE android/plugin.gradle])`. The C++ must define
`mixxx::plugins::Plugin* uborosCreatePlugin_<name>();` (global namespace).

## What the host offers (`src/plugins/pluginhost.h`)

- `Plugin::init(UserSettingsPointer)`: once at start-up. Stay idle: no thread, timer or network
  until the user uses the plugin. Register QML types here (e.g. `qmlRegisterSingletonInstance("Uboros.<Name>", 1, 0, "<Name>", obj)`, imported in the QML with `import Uboros.<Name> 1.0`). **Never register under the URI "Mixxx"**: a type added to that module before it is loaded makes the whole `import Mixxx 1.0` fail (found on the phone, 19/11/2026).
- `Plugin::createLibrarySources(parent, defaultColumns)`: entries of the library sidebar, shown
  above the USB drives. A source is a `QmlLibrarySource` wrapping a `LibraryFeature`.
- `PluginHost::setLabelHidden(label, hidden)`: hides/shows a sidebar entry by its title (e.g.
  "Example" until the user has signed in).
- `PluginHost::addPlaceholderRoot(path)`: a folder where the plugin keeps tracks it can fetch.
  Two kinds of track under it are never marked as a missing file (`TrackAvailability`, at
  start-up, when drives change and after a library scan): placeholders (hidden tracks,
  `mixxx_deleted=1`, not downloaded yet), so the plugin's lists keep showing them, and tracks
  the user put in a playlist or a crate, so they stay there after the plugin removed their file
  from its cache; `prepareTrack()` fetches it again when such a track is loaded. Any other track
  is checked like any file. Declare every folder in `init()`, and a new one when the user
  chooses it.
- `Plugin::dashboardSections()`: QML files (relative to the QML root, e.g.
  `Plugins/example/Dashboard.qml`) loaded as sections at the end of the Dashboard
  (`Mixxx.Plugins.dashboardSections`). Import the interface components with `import "../.." as Skin`.

The files of this tree touched for this: `CMakeLists.txt` (2 lines + 2 sources),
`cmake/UborosPlugins.cmake`, `packaging/android/build.gradle` (3 lines at the end),
`src/qml/qmllibrarysourcetree.cpp` (plugin sources before Rekordbox), `src/qml/qmlapplication.cpp`
(1 line: init), `res/qml/Library/Browser.qml` (hidden labels), `res/qml/DashboardMaintenance.qml` (sections).
