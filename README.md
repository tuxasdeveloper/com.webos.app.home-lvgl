# com.webos.app.home-lvgl

The webOS OSE home screen as a small native app, drawn with
[LVGL](https://lvgl.io). It does the job of the web app
[com.webos.app.home](https://github.com/webosose/com.webos.app.home) and looks
like the [webOS OSE UI guide](https://www.webosose.org/docs/guides/getting-started/webos-ose-ui-guide/)
describes, in about a tenth of the memory.

![Home screen with the app bar](screenshots/home.jpg)

| | |
|---|---|
| ![Launchpad](screenshots/launchpad.jpg) | ![Search](screenshots/search.jpg) |
| Launchpad | Search |
| ![App sorting](screenshots/sorting.jpg) | ![App bar options](screenshots/app-bar-options.jpg) |
| App sorting | App bar options |

Taken in QEMU at 1920x1080. The
[status bar](screenshots/status-bar.jpg) is a separate webOS app that opens on
top.

## Memory

Two instances, as webOS starts them, idle on a 1920x1080 screen:

| | This app | Web home |
|---|---:|---:|
| Memory of the home processes (PSS) | **6.9 MiB** | 74.1 MiB |
| Free memory of the system (`MemAvailable`) | **1310 MiB** | 1233 MiB |

[MEMORY.md](MEMORY.md) has the method, the details and how it is done.

## Features

* App bar with the default apps, up to five of your own and the running apps
* Launchpad with pages, search, search history and sorting
* Add apps to the app bar and remove them, uninstall apps
* App bar aligned left or right
* The settings are kept in db8, in the web home's kind and format

Not there yet, compared with the web home: closing an app from its popup, and
languages other than English.

## Building

The app needs the [lvgl-webos](https://github.com/tuxasdeveloper/lvgl-webos)
library. The recipes of both are in
[meta-webosose](https://github.com/tuxasdeveloper/meta-webosose) (`meta-webos`
layer, branch `wrynose`). There it is the default home screen. To go back to the
web home, set this in `webos-local.conf`:

```
WEBOS_SLIM = "false"
```

To build only this app:

```sh
bitbake com.webos.app.home-lvgl
```

With `WEBOS_SLIM = "false"`, the package installs an ordinary app next to the web home,
with the ID `com.webos.app.home.lvgl`.

## Where appinfo.json comes from

There is no `appinfo.json` in this repository. The `webos_lvgl_app` class of
`meta-webosose` writes it at build time from the recipe, together with the icon
and the Luna bus files (role, permissions and manifest) that the app needs. Its
contents depend on `WEBOS_SLIM`:

| | `WEBOS_SLIM = "true"` | `WEBOS_SLIM = "false"` |
|---|---|---|
| `id` | `com.webos.app.home` | `com.webos.app.home.lvgl` |
| `title` | Home | Home (LVGL) |
| `visible` | `false` | `true` |
| `defaultWindowType` | `system_ui` | not set |

## Files

| | |
|---|---|
| `main.c` | The app |
| `png2bin.py` | Converts the wallpapers at build time to a format that LVGL reads from the file line by line |
| `assets/` | Wallpapers and icons, from com.webos.app.home (see [NOTICE](assets/NOTICE)) |

## License

Apache License 2.0, see [LICENSE](LICENSE). The pictures in `assets/` are
Copyright (c) LG Electronics, Inc., under the same license.
