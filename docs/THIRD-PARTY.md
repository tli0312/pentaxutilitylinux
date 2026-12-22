# PentaxUtility for Linux: credits and licences

PentaxUtility is free software under the GNU GPL version 3 (see `LICENSE`).
The Linux app folder also includes these parts made by others.

| Part | Used for | Licence |
|---|---|---|
| [LibRaw](https://www.libraw.org) 0.22.3, copyright LibRaw LLC | Reading Pentax PEF and DNG files in every tool and the viewer | GNU LGPL 2.1 (`Licenses/LibRaw-LICENSE.LGPL.txt`, `Licenses/LibRaw-COPYRIGHT.txt`) |
| [stb_image and stb_image_write](https://github.com/nothings/stb), Sean Barrett | Reading and writing JPEG and PNG pictures (the JPEG writer is based on Jon Olick's jo_jpeg) | Public domain or MIT, at your choice (in the files' own text) |
| [Swift](https://swift.org) runtime and Foundation (the files named libswift*, libFoundation*, libdispatch, libBlocksRuntime) | Running the engine shared with the Mac app | Apache 2.0 with the Runtime Library Exception |
| [Avalonia UI](https://avaloniaui.net) 11.3 with SkiaSharp and HarfBuzzSharp | The window and its controls | MIT |
| [Inter](https://rsms.me/inter/) typeface, Rasmus Andersson | The app's text | SIL Open Font License 1.1 |
| [.NET](https://dotnet.microsoft.com) 8 runtime | Running the window's code | MIT |
| [libusb](https://libusb.info) 1.0, from the system | Talking to the camera over USB | GNU LGPL 2.1, not shipped with the app |

PentaxUtility's own code, including the Pixel Shift merge, the measuring tools
and the camera connection, is under the GPL version 3. The Linux engine is the
Mac app's code (github.com/tli0312/PentaxUtility), built for Linux the same
way as the Windows app's (github.com/tli0312/pentaxutilitywindows).

The camera command formats come from published documentation and testing in
the ian-morgan99 fork of libgphoto2 (LGPL-2.1), which describes Ricoh IMAGE
Transmitter 2's USB protocol, and from PentaxWifi's USB feature list. No code
from these projects, and nothing from Ricoh's closed camera SDK, is included.

Pentax and Ricoh are trademarks of Ricoh Imaging Company. PentaxUtility is not
made or endorsed by Ricoh.
