# Installing ImageMagick from Source on Windows

Building ImageMagick from source on Windows requires a modern version of Microsoft Visual Studio and Git. Rather than merely pointing to an external repository, this guide provides complete, step-by-step instructions for setting up your build environment, cloning dependencies, configuring build options, and compiling ImageMagick natively on Windows.

> **Repository Update Note:** The legacy `ImageMagick/ImageMagick-Windows` repository (`https://github.com/ImageMagick/ImageMagick-Windows`) was archived and is no longer actively maintained. Active development and build scripts for Windows now reside in the official repository: **`https://github.com/ImageMagick/Windows`**.
>
> *(If you do not need to customize compilation flags or build from source, you can download pre-compiled self-installing binary releases directly from [imagemagick.org](https://imagemagick.org/script/download.php#windows).)*

## 1. Prerequisites & Visual Studio Setup

Before cloning the source code, ensure the following tools are installed on your Windows machine:

* **Microsoft Visual Studio** (Visual Studio 2019 or Visual Studio 2022 recommended)
* **Git for Windows** (`https://git-scm.com/download/win`)
* **OpenCL SDK** *(Optional)* — Required only if you intend to enable GPU acceleration via OpenCL.

### Required Visual Studio Components

Launch the **Visual Studio Installer**, modify your installation, and verify that the following workload and individual components are selected:

1. **Workload:**
   * **Desktop development with C++**
2. **Individual Components:**
   * **Visual C++ ATL for x86 and x64**
   * **Visual C++ MFC for x86 and x64**

*(Note: Exact component names may vary slightly depending on your version of Visual Studio.)*

## 2. Clone the Repository & Dependencies

ImageMagick relies on numerous third-party delegate libraries (such as `libjpeg`, `libpng`, `libtiff`, `zlib`, and `FreeType`) to support various image formats. The Windows build repository includes helper scripts to automatically fetch the main ImageMagick source alongside all required third-party dependencies.

1. Open **Command Prompt (`cmd.exe`)** or **PowerShell** and navigate to the directory where you want to store the source code (use a short path without spaces, such as `C:\src`, to avoid path-length issues):

   ```bat
   mkdir C:\src
   cd C:\src
   ```

2. Clone the official ImageMagick Windows build repository:

   ```bat
   git clone https://github.com/ImageMagick/Windows.git ImageMagick-Windows
   cd ImageMagick-Windows
   ```

3. Run the repository cloning script to download ImageMagick 7 and its third-party delegate libraries:

   ```bat
   clone-repositories-im7.cmd
   ```

   *(Note: If you are building a specific tagged release version, you can pass the version tag as an argument, e.g., `clone-repositories-im7.cmd 7.1.2-8`.)*

## 3. Build the Configuration Utility (`Configure.exe`)

ImageMagick uses a graphical configuration wizard (`Configure.exe`) to generate custom Visual Studio solution (`.sln`) and project (`.vcxproj`) files tailored to your architecture and feature preferences.

1. Navigate into the `Configure` directory inside your cloned repository and open **`Configure.sln`** in Visual Studio.
2. In the Visual Studio toolbar at the top:
   * Set the **Solution Configuration** dropdown to **`Release`**.
   * Set the **Solution Platforms** dropdown to **`x64`** (or `Win32`/`ARM64` depending on your target architecture).
3. Build the solution by pressing **`Ctrl + Shift + B`** or selecting **Build > Build Solution** from the top menu.
4. Once compilation succeeds, locate and run the generated executable (typically found inside `Configure\Artifacts\Release\x64\bin\Configure.Release.x64.exe` or `Configure\Configure.exe`).

## 4. Configure Build Options

Running the configuration executable launches the **ImageMagick Configuration Wizard**, where you can customize your build:

### Runtime Linking Model

Choose how ImageMagick links against the Microsoft C++ Runtime and internal libraries:

* **Dynamic Multi-threaded DLL runtimes (`IM7.Dynamic.x64.sln`)** *(Recommended)*
  Builds ImageMagick libraries (`CORE_RL_MagickCore_.dll`, `CORE_RL_MagickWand_.dll`) and image format coders as modular DLLs. This results in smaller executables and allows dynamic loading of modules.
* **Static Multi-threaded DLL runtimes (`IM7.StaticDLL.x64.sln`)**
  Links ImageMagick's internal libraries statically into the executables while still linking dynamically to the Windows C/C++ runtime DLLs.
* **Static Multi-threaded runtimes (`IM7.Static.x64.sln`)**
  Produces completely standalone executables with all ImageMagick code and Windows runtime libraries statically linked inside.

### Additional Build Settings

Within the wizard, you can also adjust:

* **Quantum Depth (`Q8`, `Q16`, or `Q32`):** Defaults to `16` bits per channel. Choose `Q8` for lower memory usage and faster processing, or `Q16` for high color precision.
* **HDRI Support:** Enabled by default in ImageMagick 7 for floating-point pixel accuracy.
* **OpenMP / OpenCL:** Toggle multi-core CPU parallelization (`OpenMP`) or GPU acceleration (`OpenCL`).
* **Target Architecture:** Select `x64`, `Win32` (x86), or `ARM64`.

Click **Next** through the wizard pages and click **Finish** to generate the corresponding Visual Studio solution file in the root of your `ImageMagick-Windows` folder.

## 5. Compile ImageMagick

1. Return to the root `ImageMagick-Windows` directory and open the generated solution file (for example, **`IM7.Dynamic.x64.sln`**) in Visual Studio.
2. Verify that the top toolbar is set to **`Release`** and **`x64`** (matching the choices you made in the Configuration Wizard).
3. Select **Build > Build Solution** (or press **`Ctrl + Shift + B`**).
   * *Note: Compiling ImageMagick and all third-party delegate libraries from scratch can take several minutes depending on your CPU.*
4. Once the build finishes, your compiled binaries (`magick.exe`), DLLs, and configuration XML files will be located in the **`Artifacts\bin`** (or `Output\bin`) folder.

## 6. Verify the Installation

To test your freshly compiled Windows build:

1. Open **Command Prompt (`cmd.exe`)** and navigate to the output `bin` directory:

   ```bat
   cd C:\src\ImageMagick-Windows\Artifacts\bin
   ```

2. Verify the version, build features, and active delegates:

   ```bat
   magick -version
   magick -list configure
   ```

3. Generate a test image using ImageMagick's built-in logo wizard and inspect its properties:

   ```bat
   magick logo: test_logo.png
   magick identify test_logo.png
   ```

4. *(Optional)* To use `magick` from any terminal window, add the full path of your `Artifacts\bin` folder to your Windows **`PATH`** environment variable.

## 7. Using ImageMagick Programmatically (C/C++)

If you are compiling ImageMagick on Windows to integrate **`MagickCore`**, **`MagickWand`**, or **`Magick++`** into your own C/C++ Visual Studio project:

1. **Include Directories:** Add the `Artifacts\include` directory (or the root source headers) under **Project Properties > C/C++ > General > Additional Include Directories**.
2. **Library Directories:** Add `Artifacts\lib` under **Project Properties > Linker > General > Additional Library Directories**.
3. **Linker Dependencies:** Add the `.lib` files (`CORE_RL_MagickCore_.lib`, `CORE_RL_MagickWand_.lib`, `CORE_RL_Magick++_.lib`) under **Project Properties > Linker > Input > Additional Dependencies**.
4. **Runtime DLLs:** Ensure the compiled `.dll` and `.xml` files from `Artifacts\bin` are placed in the same folder as your application's `.exe` (or in your system `PATH`).

## 8. Troubleshooting Common Windows Build Issues

* **Missing ATL/MFC Header Errors (`afxres.h` or `atlbase.h` not found):**
  Open the **Visual Studio Installer**, click **Modify**, and ensure both **Visual C++ ATL** and **Visual C++ MFC** components are installed for your target architecture.
* **Path Length Errors During Compilation:**
  Windows APIs can fail when nested build paths exceed 260 characters. Clone the repository into a shallow root folder such as `C:\IM` rather than inside `C:\Users\<Username>\Documents\...`.
* **OpenMP or OpenCL Compilation Errors:**
  If you do not have an OpenCL SDK installed or encounter compiler mismatches with OpenMP, re-run `Configure.exe`, uncheck **Enable OpenCL** and/or **Enable OpenMP**, regenerate the `.sln` file, and rebuild.
* **Missing DLLs When Running `magick.exe`:**
  If Windows reports missing `VCRUNTIME140.dll` or `MSVCP140.dll` on another machine, install the latest [Microsoft Visual C++ Redistributable](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist) or rebuild ImageMagick using the **Static (`IM7.Static.x64.sln`)** configuration.