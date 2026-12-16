# Windows release candidate

Extract the entire archive to a writable folder. Double-click **Launch Workbench.cmd**. Keep the `build` and `assets` directories next to the launcher. The launcher selects the resource directory; launching the executable from an arbitrary working directory is not supported.

Requirements: Windows x64, an updated Vulkan driver, Microsoft Visual C++ 2015–2022 x64 runtime, and a GPU supporting buffer device address, acceleration structures and Ray Query for the workbench. **Launch Raster.cmd** starts the ordinary raster path without ray-tracing features. A Vulkan SDK is needed for building and validation, not ordinary playback.

The main showcase is Animated mirrors. Other workbench scenes include rough reflections, GPU visibility, reflection sampling, character locomotion and stairs. Drag to orbit, scroll to zoom, and use the visible controls. Character scenes support arrow-key travel.

Skinned-hit history, boundary protection, variance-guided reconstruction, adaptive sampling and final-frame TAA are experiments. Keep defaults for a baseline demonstration. Variance filtering has no established general performance or quality benefit.

## Creating a candidate from source

Run from the repository root:

```powershell
.\tools\verify-portfolio.ps1
python tools/audit-publication.py
.\tools\package-release.ps1
.\tools\verify-release.ps1 -Directory build/releases/<candidate-folder>
```

The archive under `build/releases` contains runtime assets, shaders and app-local DLLs. It excludes sources, tests, courses, Chinese documents, Unity tools and benchmark archives. Its manifest records the source commit, dirty state and SHA-256 of every included input. A dirty candidate is a local preview, not a tagged release.

Before publishing, test the extracted archive using both launchers on the target machine, inspect validation logs, review third-party and asset redistribution permissions, and record the driver/GPU and acceptance report. The package does not bundle the Microsoft runtime or Vulkan driver. Dependency notices are collected from vendored sources and the vcpkg installation. Asset redistribution permission must be reviewed separately. Do not claim cross-vendor compatibility from one laptop test.
