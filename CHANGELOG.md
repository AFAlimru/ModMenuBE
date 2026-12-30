# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [0.4.0] - 2026-12-30

### Added

- Windows: key conflicts. ModMenuBE looks for key bindings in the settings files of the installed mods and marks mods that use the same keys with a red "Key conflict" badge, and those where only one combination contains the other (`X` and `C+X`) with a yellow "Key overlap" badge. The details page lists a mod's keys, what else uses them and which ones Minecraft uses too. Mods do not need to declare anything; keys that are not stored in a settings file cannot be found. Keys are shown under the name the mod's own translations give them (language files or the mod's DLL, read while the game runs).

### Fixed

- Windows: the Mods button on the title screen no longer disappears when another mod, such as Tessera, has already hooked the game's menu event handler. Both hooks now stay active.
- Windows: the game no longer ignores the first click after the menu was opened with a mouse click, such as on the Mods button, and closed again.
- Windows: Esc closes the menu on the first press again when the menu was last closed with Esc.

## [0.3.0] - 2026-12-10

### Added

- Windows: a Mods button on the title screen and the pause screen. It is added on Minecraft 1.26.45, 1.26.51, 1.26.52 and 1.26.60 when the game files match a checked build; on other builds ModMenuBE works as before through the F8 key. Resource packs can place the button themselves with the `button.modmenu.open` event (see `integration/RESOURCE_PACKS.md`). Thanks to XuanDiNa.
- Windows: mods can ship a versioned `modmenu.settings.json` with switches, sliders, text fields and key combinations that are only saved when you press Apply (see `integration/README.md`). Thanks to XuanDiNa.
- Windows: the Workspace API (`ModMenu_GetWorkspaceApi`), which lets a mod show its own pages in ModMenuBE and open its own interface from there (see `integration/WORKSPACES.md`). Thanks to XuanDiNa.
- The menu key can be a key combination, and key fields in mod settings have an Unbind button. Esc cancels key capture, and ModMenuBE's own key cannot be unbound.

### Fixed

- LeviLauncher can install ModMenuBE next to a LeviLamina 26.60.7 client build again: the LeviLamina requirement starts at 26.60.8, the first release published with a `lip.toml`, so the launcher moves LeviLamina to that build instead of failing.

## [0.2.1] - 2026-11-22

### Fixed

- Windows: clicks in the menu work again when another mod's overlay (seen with arke) takes the game window's mouse button messages; the menu reads the mouse buttons directly while it is open.
- Android: the menu is also drawn on devices whose game presents frames with `eglSwapBuffersWithDamageKHR`/`EXT`. When it cannot be drawn at all (for example a game rendering with Vulkan), a message says so instead of the menu silently closing.

## [0.2.0] - 2026-11-13

### Added

- Android build for LeviLauncher-Android (`ModMenuBE-0.2.0-arm64-v8a.levipack`): the same menu, opened from a MOD button styled like the game's touch buttons at the top centre. Move, resize or fade it in LeviLauncher's HUD editor; the settings can open that editor or reset the button. LeviLauncher's floating buttons are hidden while the menu is open.
- Command buttons on a mod's page. Commands a mod registers with LeviLamina are found automatically (the button types the command into the chat for you to finish); `modmenu.json` `commands` and the new `addCommand` (C API version 2) add exact commands that are sent directly. Windows only.
- A Playback adapter: start, pause and stop recording from ModMenuBE.
- A logo (`icon.png`) for the mod list, LeviMC Mods and launchers.
- A dialog after enabling or disabling a mod saying that Minecraft has to be restarted.

### Fixed

- Opening the menu no longer crashes when the system's Chinese font cannot be read (seen on Samsung phones); other fonts are tried, then the built-in one.

## [0.1.1] - 2026-11-13

### Added

- `lip.toml`, so ModMenuBE is listed on LeviMC Mods and can be installed from LeviLauncher's mod browser.
- GitHub Actions that build the mod and attach `ModMenuBE-client-windows-x64.zip` to each release.

### Fixed

- Chinese, Japanese and Korean input methods can type into the search box and settings fields.
- Characters outside the preloaded font set (typed text, mod names and descriptions) are added to the font as they appear instead of showing as boxes.

## [0.1.0] - 2026-11-10

### Added

- First release: in-game mod list (F8), search, details with README, enable/disable, settings screens (`modmenu.json`, C API, generic JSON editor) and update checks.

[Unreleased]: https://github.com/AFAlimru/ModMenuBE/compare/v0.4.0...HEAD
[0.4.0]: https://github.com/AFAlimru/ModMenuBE/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/AFAlimru/ModMenuBE/compare/v0.2.1...v0.3.0
[0.2.1]: https://github.com/AFAlimru/ModMenuBE/compare/v0.2.0...v0.2.1
[0.2.0]: https://github.com/AFAlimru/ModMenuBE/compare/v0.1.1...v0.2.0
[0.1.1]: https://github.com/AFAlimru/ModMenuBE/compare/v0.1.0...v0.1.1
[0.1.0]: https://github.com/AFAlimru/ModMenuBE/releases/tag/v0.1.0
