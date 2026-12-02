# Third-party notices

Original SurfaceLab contributions use the repository MIT license. Bundled components retain their own notices and license terms; the project name does not replace their attribution.

| Component | Files | Evidence / license |
| --- | --- | --- |
| Dear ImGui | `jni/include/ImGui/`, `jni/src/ImGui/` | Inherited snapshot identifies `1.92.0 WIP`, numeric version `19191`. Copyright 2014–2025 Omar Cornut. MIT text in `LICENSES/Dear-ImGui-MIT.txt`; this refactor does not upgrade the snapshot. |
| ImGui's embedded default font and imstb components | Within ImGui | Keep the in-source font notices. Full texts are also provided in `LICENSES/ProggyClean-MIT.txt` and `LICENSES/stb-dual-license.txt`. |
| ANativeWindowCreator | `jni/include/native_surface/ANativeWindowCreator.h` | MIT notice in the original header: Copyright 2023 AFan4724, project `AFan4724/AndroidSurfaceImgui-Enhanced`. Full notice also in `LICENSES/NativeSurface-MIT.txt`. |
| Android Vulkan wrapper | `jni/include/Android_Graphics/vulkan_wrapper.h`, matching `.cpp` | Copyright 2016 Google Inc.; Apache-2.0 as recorded in both files. Full text in `LICENSES/Apache-2.0.txt`. |
| stb_image v2.28 | `jni/include/My_Utils/stb_image.h`, implementation unit | Sean Barrett and contributors; original dual-license notice is retained at the end of the implementation file and in `LICENSES/stb-dual-license.txt`. |
| Roboto Medium | `assets/fonts/Roboto-Medium.ttf` | Copyright 2011 Google Inc. All Rights Reserved. Font metadata identifies Apache-2.0. Sourced unchanged from `ocornut/imgui` tag `v1.91.9b`, `misc/fonts/Roboto-Medium.ttf`. See the font README and `LICENSES/Apache-2.0.txt`. |

The existing Android rendering/platform adapters and the local SF/input implementation were inherited from the supplied demo. Existing notices are retained. Their original repository revision was not supplied; no new upstream revision is claimed for them.

The source distribution omits the previous custom Chinese font, Font Awesome arrays, Freetype archives, JSON copies, legacy payload branch and bundled platform-tools.
