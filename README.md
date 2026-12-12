# Animori for PSP

Animori is an anime-streaming-oriented HTTPS browser homebrew for PlayStation Portable. It is built on the open-source [Tilefinch browser engine](https://github.com/stjanovitz/tilefinch), pinned at v0.1.59 with a small Animori patch set. The browser provides a generated Animori start page, provider shortcuts, address-bar aliases, and four packaged themes.

## Features

- Animori start page with Laftel, Crunchyroll, Netflix, Disney+, and Prime Video links.
- Type `laftel`, `crunchyroll`, `netflix`, `disney+`, or `prime video` in the address bar to open that provider directly.
- Four named chrome palettes in Settings → Themes: **Netflix Red**, **Laftel Purple**, **Disney Deep Mint**, and **Crunchyroll Orange**. The first-run default is Netflix Red; the choice is saved in the browser profile.
- Tilefinch’s HTTPS transport, HTML/CSS/JavaScript engine, bookmarks, history, tabs, and browser settings remain available.
- Upstream MIT license and third-party notices are included in the package.

## Install

Download the latest **Animori PSP ZIP** from [GitHub Releases](https://github.com/Megiddo-Cmd/Animori/releases). Extract the `Animori` folder into `ms0:/PSP/GAME/` (or the matching `PSP/GAME/` folder on your Memory Stick). In the PSP XMB, open **Game → Memory Stick → Animori**.

The upstream engine targets PSP-2000/3000-class hardware; PSP-1000 is not supported by Tilefinch. A Wi-Fi connection is required for online browsing.

## Build from source

Clone this repository with its pinned engine submodule, then use the PSPDEV toolchain:

```sh
git clone --recurse-submodules https://github.com/Megiddo-Cmd/Animori.git
cd Animori
export PSPDEV=/path/to/pspdev
./scripts/build-psp.sh
```

The build script applies `patches/tilefinch/animori.patch`, fetches and verifies the upstream transport dependencies, builds the PSP EBOOT/install tree, and writes a ZIP under `build/`. GitHub Actions performs the same cross-build on pushes to `main` and uploads a commit-specific Release asset.

To run upstream host tests after applying the patch:

```sh
./scripts/apply-tilefinch-patch.sh
cmake --preset dev -S engine/tilefinch -DPSP_BROWSER_ENABLE_WEB_FONTS=OFF -DPSP_BROWSER_ENABLE_GIF=OFF -DPSP_BROWSER_USE_COMPILER_CACHE=OFF '-DCMAKE_C_FLAGS=-D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE'
cmake --build engine/tilefinch/build-preset-dev --target tilefinch-browser-profile-tests tilefinch-omnibox-tests --parallel
ctest --test-dir engine/tilefinch/build-preset-dev -R 'tilefinch-browser-profile-tests|tilefinch-omnibox-tests' --output-on-failure
```

## Streaming compatibility

Animori is a PSP browser, not a DRM bypass or service-specific native client. The listed providers’ current websites may require modern JavaScript, codecs, account flows, or DRM facilities that the PSP cannot provide. The shortcuts only open official HTTPS destinations; **Netflix, Disney+, Crunchyroll, Prime Video, or Laftel playback is not guaranteed**. The upstream engine is experimental, and compatibility depends on the PSP model, firmware, network, and the individual site.

## Licensing

Animori’s project files retain their repository license. Tilefinch is MIT-licensed; its license and `THIRD_PARTY_NOTICES.md` are retained in `engine/tilefinch/` and staged into the install package. See the upstream notices for bundled dependency attributions.
