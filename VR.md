# CemuVR — OpenXR theater mode

This fork adds a native OpenXR layer to Cemu's Vulkan backend. Phase 1 ("theater
mode") shows the TV output on a virtual screen in any OpenXR headset while the
desktop window keeps mirroring. Verified end-to-end against the Meta XR Simulator
(session reaches FOCUSED, frames composited at 1920x1080).

## Enabling VR

Either:

- **Settings** → General settings → Graphics → check **"VR headset output (OpenXR)"**, or
- set the environment variable `CEMU_VR=1` before launching.

VR activates when a game boots (the renderer is created at game launch). Requires
the Vulkan backend and an active OpenXR runtime (SteamVR, Meta Quest Link,
Virtual Desktop, or the Meta XR Simulator). If no runtime or headset is found,
Cemu logs the reason and continues rendering flat.

## Options

| Setting (settings.xml, `<Graphic>`) | Default | Meaning |
| --- | --- | --- |
| `VREnabled` | false | Same as the settings checkbox |
| `VRScreenDistance` | 2.0 | Virtual screen distance in meters |
| `VRScreenWidth` | 2.4 | Virtual screen width in meters |

The screen auto-places in front of your gaze when the session gains focus.
Re-place it any time with the **"Recenter VR screen"** hotkey (bindable under
Options → Hotkey settings).

## Testing without a headset (Meta XR Simulator)

Point the per-process runtime override at the simulator manifest and launch a game:

```
set XR_RUNTIME_JSON=<path-to-simulator>\meta_openxr_simulator_win64.json
set CEMU_VR=1
Cemu.exe -g "<path-to-game>.rpx"
```

The simulator window shows the composited headset view; check `log.txt` for
`OpenXR: session created`.

## Architecture notes

- `src/Cafe/HW/Latte/Renderer/Vulkan/VR/OpenXrManager.*` — runtime connection,
  `XR_KHR_vulkan_enable2` interop (VkInstance/VkPhysicalDevice/VkDevice are created
  through the runtime when VR is on), session/swapchain, quad-layer compositor.
- `src/Cafe/HW/Latte/Renderer/Vulkan/VR/VulkanRendererVR.cpp` — blits the finished
  TV backbuffer into the XR swapchain inside the normal frame command buffer.
- `xrWaitFrame` runs on a dedicated thread so headset refresh pacing never blocks
  the emulator's present path; presents that arrive before the compositor wants a
  frame skip VR submission and the compositor reprojects.
- Everything is guarded by `ENABLE_OPENXR` (CMake option, default ON for Windows;
  requires `ENABLE_VULKAN`).

## Per-game VR profiles

`src/Cafe/HW/Latte/Renderer/Vulkan/VR/VRGameProfile.h` defines the per-title
enhancement layer, modeled on Crementif's BotW-BetterVR (MIT) but running
in-process. A profile is matched by title ID when a game boots with VR active,
registers HLE hooks via `osLib_addFunction` (called from graphic-pack ASM patches
in the game's PPC code), and reads headset state through
`OpenXrManager::LocateEyeViews`. Games without a profile use theater mode.

Profile skeletons exist for Wind Waker HD and Mario Kart 8
(`VR/profiles/`); their camera hook sites still need reverse engineering and
matching graphic packs. BotW itself is covered by running BotW-BetterVR's layer
against this fork (verified compatible — it attaches through Cemu's exported
modding interface).

Planned next: stereo projection layers (XrCompositionLayerProjection + per-eye
swapchains) so profiles can render true stereo, VR controller/headset motion
mapped onto the GamePad motion API, then the first real camera hook for WWHD.
