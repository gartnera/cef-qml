# Flatpak and the `cef-qml` launcher

Releases ship cef-qml as a Flatpak, `io.github.gartnera.CefQml`: the
`cef-qml` launcher, the `CefQml`, `CefQml.Components`, `ServoQml` and
`WebKitQml` modules, Chromium (CEF), Servo and WPE WebKit, on Qt 6.11 from
the KDE 6.11 runtime (Flathub). Your browser frame is plain QML that lives
outside the Flatpak; nothing needs a build step to change it.

## Installing

```sh
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
flatpak install --user cef-qml-v0.1.0-x86_64.flatpak   # from the releases page
flatpak run io.github.gartnera.CefQml
```

With the `flathub` remote added, installing the bundle also installs the KDE
6.11 runtime from it if missing (checked in a clean container). The app
then shows up in your desktop's launcher as "cef-qml". Ubuntu does not ship Flatpak by default: `sudo apt install flatpak`.

## The launcher

`cef-qml` (the Flatpak's command; also `bin/cef-qml` in a tarball or an
install) runs a QML file with the modules above on the import path:

| Command | Runs |
|---|---|
| `cef-qml` | `main.qml` from your frame directory, else the bundled reference browser |
| `cef-qml --dev` | `dev.qml` from there (or the bundled one): reloads `BrowserApp.qml` on save |
| `cef-qml file.qml` | that file |
| `cef-qml --init [--force]` | copies the reference browser (`main.qml`, `dev.qml`, `BrowserApp.qml`) into your frame directory; `--force` overwrites |
| `cef-qml --help` | usage |

Any other argument reaches QML through `Qt.application.arguments`; the
reference browser opens arguments that look like addresses as tabs
(`flatpak run io.github.gartnera.CefQml https://example.com`).

Your frame directory is `$XDG_CONFIG_HOME/cef-qml`. Inside the Flatpak that
is `~/.var/app/io.github.gartnera.CefQml/config/cef-qml/`, which the app can
always read without extra permissions; outside, usually `~/.config/cef-qml/`.
Browser profiles live in the app's data directory
(`~/.var/app/io.github.gartnera.CefQml/data/cef-qml/`).

## Writing a frame

Start from `--init` and edit `BrowserApp.qml`, or write your own `main.qml`.
A frame can import:

- `CefQml`, `CefQml.Components` ([API](api.md), [components](components.md)),
  `ServoQml` and `WebKitQml` ([engines](engines.md));
- the Qt modules of the KDE runtime (Qt Quick, Controls, Layouts, Shapes,
  Multimedia, ...);
- QML files and JavaScript next to it, by relative path.

C++ QML plugins of your own would have to be built against the runtime's
Qt; a frame that needs them is better off as its own application.

To keep the frame somewhere else (a git checkout, say), let the app read
that directory and pass the file:

```sh
flatpak override --user --filesystem=~/src/mybrowser:ro io.github.gartnera.CefQml
flatpak run io.github.gartnera.CefQml ~/src/mybrowser/main.qml
```

A symlink from the frame directory to a directory outside it does not work
without such an override: the app cannot see the target.

## Permissions

The Flatpak gets network access, Wayland (X11 as a fallback), the GPU,
PulseAudio, and the Downloads directory (for browser downloads). Chromium
and WPE WebKit run without their own sandboxes inside it, as in every other
cef-qml build; the Flatpak sandbox is the boundary.

## Building

From the repository root, with `flatpak-builder` (WPE WebKit takes a few
hours the first time; the build cache keeps it afterwards):

```sh
flatpak-builder --user --install-deps-from=flathub --force-clean \
  --repo=flatpak-repo flatpak-build flatpak/io.github.gartnera.CefQml.yml
flatpak build-bundle flatpak-repo cef-qml.flatpak io.github.gartnera.CefQml
```

The manifest (`flatpak/io.github.gartnera.CefQml.yml`) builds:

- Ruby (build-only; WebKit's code generators need it);
- WPE WebKit with `scripts/build-wpewebkit.sh`, the same script and options
  as the tarball;
- cef-qml with `-Dservo=enabled -Dwebkit=enabled`. The CEF distribution,
  Servo's crates and the prebuilt SpiderMonkey are sources of the module,
  since a Flatpak build has no network.

Servo's crates are listed in `flatpak/cargo-sources.json`, generated from
`servo/Cargo.lock`; rerun `scripts/flatpak-cargo-sources.py` after changing
the lock file (CI checks that they match). The list also holds the packages
of the lock files the `mozjs_*` crates ship, which their build scripts
resolve through cbindgen; the script downloads those few crates to read
them, so it needs network access. When `subprojects/cef.wrap` or
the `mozjs_sys` version changes, update the matching sources in the manifest.

CI (`.github/workflows/flatpak.yml`) builds the bundle in Flathub's
`kde-6.11` container for pull requests that touch the Flatpak and for manual
runs (as a workflow artifact), and publishes it on `v*` tags as the GitHub
release.
