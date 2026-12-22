# Memory: this app and the web home

**At idle the two home processes together use 6.9 MiB (PSS), where those of the
web home use 74.1 MiB. The system has 77 MiB more available.**

These figures are for software rendering. LVGL draws with OpenGL ES by default
since lvgl-webos has it, which takes more: on a Raspberry Pi 5, CPU and GPU memory
together are 36 to 44 MB while home shows and 26 MB while it is hidden, against
7 MB in software. The lvgl-webos README says how to choose.

## Measured

QEMU x86-64 guest, 2 GiB RAM, 1920x1080, one output. For the web home,
`com.webos.app.home` 0.1.0-41 was installed in place of this app. Each figure is
the median of three boots, read 120 s after the guest came up, with the home
screen showing and nothing touched. Swap was unused. Values are in MiB.

"First version" is this app when it still used SDL and OpenGL ES.

| | This app | Web home | First version |
|---|---:|---:|---:|
| **Home processes, PSS** | **6.9** | 74.1 | 97.5 |
| Home processes, private | 2.4 | 42.2 | 79.4 |
| Home processes, RSS | 19.1 | 266.3 | 163.4 |
| PSS of all processes | 792 | 837 | 863 |
| `MemAvailable` (higher is better) | 1310 | 1233 | 1175 |
| `Shmem` | 162 | 197 | 211 |

webOS starts one instance for each display ID, two here. The compositor holds
half of the screen buffer in the PSS of this app: counted in full, the app uses
about 11 MiB.

One instance on its own:

| | PSS |
|---|---:|
| Home screen | 6.2 |
| Launchpad open | 7.2 |
| After a search | 7.5 |
| Display without an output | 0.7 |

## How

* **No OpenGL and no SDL**, with software rendering. SDL's renderer then only
  showed the picture, and for that loaded Mesa and LLVM and kept three more
  copies of the screen. Frames now go to the compositor through `wl_shm`.
* **One screen buffer.** LVGL draws into a buffer of 54 lines. A second
  screen-sized buffer exists only while something moves, and is given back after
  half a second.
* **Wallpapers stay in their files.** Unpacked at build time, they are read line
  by line while drawing. They were 8 MiB each in the heap.
* **An instance without a screen waits.** It creates nothing until its display
  has an output.
* **The text cursor does not blink**, which would keep the second buffer.

Most of this is in the [lvgl-webos](https://github.com/tuxasdeveloper/lvgl-webos)
library, so other apps that use it have it too.

## The price: disk space

The unpacked wallpapers take 11.9 MiB.

| | Package | Installed |
|---|---:|---:|
| This app, with `lvgl-webos` and LVGL | 3.5 MiB | 13.3 MiB |
| Web home | 2.4 MiB | 5.7 MiB |

## Not measured

Real hardware such as a Raspberry Pi, two connected displays, and memory after
long use. A second connected display should add about as much as the first.
