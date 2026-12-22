# AgIsoStack DDOP Generator

## Overview

This program allows you to create, save, load, and edit ISO11783 device descriptor object pools (DDOP) for use with communicating with an ISOBUS task controller.

It is written in C++ and is based on the DDOP objects from [AgIsoStack++](https://github.com/Open-Agriculture/AgIsoStack-plus-plus), with a simple GUI created with [Dear ImGui](https://github.com/ocornut/imgui) on SDL3 and OpenGL 3.

When used in combination with AgIsoStack (or any other TC client), it provides an easy way to visualize your DDOP, build a binary version of it, and easily deserialize it back into C++ objects if you want to interact with a DDOP in your own application.

![Main Screen Image](docs/images/example1.png)

### Features

* Supports dynamically editing any DDOP or creating one from scratch
* Compatible with both TC version 3 and 4, and detects which one a file uses when opening it
* Opens a DDOP passed on the command line, so it can be registered as your `.ddop` handler
* Basic object pool error checking to help you find errors before loading onto a TC
* Saves DDOPs as `.ddop` by default and still opens `.iop` DDOPs from 1.2.0 and earlier (the extension is a convention; ISO 11783 only defines the binary layout)
* Exports the same pool as an ISOXML `TASKDATA.XML`
* Exports the pool as a C/C++ header that firmware can include, with named constants for its object IDs, element numbers and DDIs
* Looks each DDI up in the ISO 11783-11 data dictionary and shows its name next to the number
* Completely free and open source alternative to many paid products!

### Using it

**File → New** starts an empty DDOP and asks for your device information; **File → Open** loads an existing one. `EXAMPLE.ddop`, `EXAMPLE_V4.ddop` and `TASKDATA.XML` in [examples/](examples/) are there to open and poke at; the XML goes in through **File → Import ISOXML**.

**File → Import ISOXML** reads the device description in an ISOXML TASKDATA.XML, and asks you to pick a device if the file holds several. **File → Save** then asks for a new file name, as it writes a binary DDOP.

The left pane is the object tree, and whatever you select in it is edited in the right pane. **Create Object** adds a device element, process data, property or value presentation, and a device element gains children by referencing objects that already exist.

**Edit → Check for Errors** serializes the pool and reports what a task controller would reject, including device elements that share an element number. **File → Save** writes the binary DDOP, and **File → Export as ISOXML** writes the same pool as a TASKDATA.XML.

### Using a DDOP in firmware

**File → Export as C/C++** writes the pool as a plain C99 header that C and C++ code can include. It holds the binary pool, byte for byte what **Save as** writes at the version you pick, its size and TC version, and a constant for every object ID, device element number and DDI. The constants are named from the designators, and the header's file name is the prefix of every name, so `sprayer_ddop.h` gives names such as:

```c
#include "sprayer_ddop.h"

SPRAYER_DDOP_DATA                  /* the binary pool, SPRAYER_DDOP_SIZE bytes */
SPRAYER_DDOP_DET_BOOM_ID           /* object ID of the device element "Boom" */
SPRAYER_DDOP_DET_BOOM_ELEMENT      /* its element number */
SPRAYER_DDOP_DPD_ACTUAL_RATE_DDI   /* DDI of the process data "Actual Rate" */
```

A designator with no ASCII letters or digits, such as `%`, is named by its object ID, and so are objects whose names would clash, such as `SPRAYER_DDOP_DET_SECTION_obj30_ID`.

The header doesn't update itself, so export it again after every change to the DDOP. Change the device's structure label too, or a task controller that already stored the old pool keeps using it.

Every source file that uses the pool gets its own copy of it, so use it in only one. Give each header its own file name as well: when two have the same name, a source file that includes both only gets the first.

With AgIsoStack++, export **Version 4** and load it into a pool for the TC client, which converts the pool if the task controller only supports version 3. That doesn't shorten designators, so keep them within version 3's limit of 32 bytes:

```cpp
auto ddop = std::make_shared<isobus::DeviceDescriptorObjectPool>(SPRAYER_DDOP_TC_VERSION);

if (ddop->deserialize_binary_object_pool(SPRAYER_DDOP_DATA, SPRAYER_DDOP_SIZE, isobus::NAME(0)))
{
	// The device's NAME has to be the one your ECU claims, or the task controller can reject the pool
	auto device = std::static_pointer_cast<isobus::task_controller_object::DeviceObject>(ddop->get_object_by_id(0));
	device->set_iso_name(ecu->get_NAME().get_full_name());

	client->configure(ddop, ...);
}
```

If your firmware uploads `SPRAYER_DDOP_DATA` as it is, pick the version your task controller uses and set the device's NAME in the editor before you export.

### TC version 3 or 4

A DDOP file does not record which task controller version it was built for. **File → Open** asks which version to read it as, and **Save As** asks which version to write.

Both versions encode every object the same way, except the device object:

|  | Version 3 | Version 4 |
|---|---|---|
| Device object | ends after the localization label | adds an extended structure label (up to 32 bytes) |
| Designators | up to 32 bytes | up to 128 bytes |

ISO 11783-10 caps a designator at 32 characters in either version, and this editor enforces neither limit. Saving at version 3 does not shorten a designator you typed while editing at version 4, so keep them short yourself. If a file will not open at the version you picked, open it again at the other one.

Which version to save depends on how your client uploads the DDOP. If it hands AgIsoStack++ the deserialized pool object, save at version 4: the stack lowers the version to match the server, but never raises it. If it uploads the saved bytes, they are sent unchanged, so save at the version your TC uses: only a version 4 TC expects the extra device object bytes.

### Releases

Prebuilt binaries for Windows, Linux and macOS 11+ (Apple Silicon) are attached to every [release](https://github.com/Open-Agriculture/AgIsoDDOPGenerator/releases).

The Linux binary has SDL3 built in and links OpenGL dynamically:

```
sudo apt install libgl1 libopengl0
```

The file dialogs (Open, Import ISOXML, Save as, Export as ISOXML, Export as C/C++) need `xdg-desktop-portal` (GNOME and KDE ship it) or `zenity`.

The Linux archive also carries a desktop entry, a MIME definition and the application icon. Install
them to open a DDOP by double-clicking it:

```
sudo install -Dm644 agisoddopgenerator.desktop /usr/share/applications/agisoddopgenerator.desktop
sudo install -Dm644 agisoddopgenerator.xml /usr/share/mime/packages/agisoddopgenerator.xml
sudo install -Dm644 agisoddopgenerator.svg /usr/share/icons/hicolor/scalable/apps/agisoddopgenerator.svg
sudo install -Dm644 agisoddopgenerator.svg /usr/share/icons/hicolor/scalable/mimetypes/application-x-iso11783-ddop.svg
sudo install -Dm755 AgIsoDDOPGenerator /usr/local/bin/AgIsoDDOPGenerator
sudo update-mime-database /usr/share/mime
sudo update-desktop-database /usr/share/applications
sudo gtk-update-icon-cache /usr/share/icons/hicolor
xdg-mime default agisoddopgenerator.desktop application/x-iso11783-ddop
```

The second icon copy is the one file managers look up by MIME type. The last four commands come from
the `shared-mime-info`, `desktop-file-utils`, `libgtk-3-bin` and `xdg-utils` packages.

`cmake --install` installs the same files under `${CMAKE_INSTALL_PREFIX}/share` and does not refresh
the caches.

A `.ddop` file is recognized by its name. A `.iop` DDOP saved by an earlier version is recognized by
its `DVC` header instead, because
[AgIsoVirtualTerminal](https://github.com/Open-Agriculture/AgIsoVirtualTerminal) pools use that
extension too. Pools starting with another object are not recognized.

Windows and macOS have no installer or app bundle yet, so pass the file on the command line.

The macOS binary is unsigned, so Gatekeeper quarantines it on download. Clear the quarantine flag:

```
xattr -dr com.apple.quarantine AgIsoDDOPGenerator
```

### Compilation

This project is built with CMake.

Make sure you have all the dependencies installed.

```
sudo apt install cmake build-essential libgl1-mesa-dev libxext-dev libx11-dev libxcursor-dev libxi-dev libxfixes-dev libxrandr-dev libxss-dev libxtst-dev libdbus-1-dev
```

Clone the repo. The submodules are not optional - if you already cloned without them, run `git submodule update --init --recursive`:

```
git clone https://github.com/Open-Agriculture/AgIsoDDOPGenerator.git --recurse-submodules
```

Then compile with CMake:

```
cd AgIsoDDOPGenerator
cmake -S . -B build
cmake --build build
```

Then run `./build/AgIsoDDOPGenerator`.

### Community

Bug reports and feature requests belong in [Issues](https://github.com/Open-Agriculture/AgIsoDDOPGenerator/issues). For everything else, the Open-Agriculture community is on [Discord](https://discord.gg/uU2XMVUD4b) and [Telegram](https://t.me/+kzd4-9Je5bo1ZDg6).

### License

MIT, see [LICENSE](LICENSE). Contributions are welcome under the [code of conduct](CODE_OF_CONDUCT.md).
