# Building NetMD Wizard Pro on Windows (MSYS2 / UCRT64)

1. Install [MSYS2](https://www.msys2.org/) (e.g. `winget install MSYS2.MSYS2`), open the **MSYS2 UCRT64** shell.
2. Install the toolchain and libraries:

   ```sh
   pacman -Syu
   pacman -S --needed make mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \
       mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-pkgconf \
       mingw-w64-ucrt-x86_64-qt5-base mingw-w64-ucrt-x86_64-qt5-tools \
       mingw-w64-ucrt-x86_64-libusb mingw-w64-ucrt-x86_64-libgcrypt \
       mingw-w64-ucrt-x86_64-libcdio mingw-w64-ucrt-x86_64-libcdio-paranoia \
       mingw-w64-ucrt-x86_64-taglib
   ```

3. Build and install the bundled netmd++:

   ```sh
   cd netmd_plusplus
   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON -DCMAKE_INSTALL_PREFIX=/ucrt64
   cmake --build build && cmake --install build
   cd ..
   ```

4. Build the GUI (use *MSYS Makefiles*, the version script needs `sh`):

   ```sh
   cmake -S . -B ../build_gui -G "MSYS Makefiles" -DCMAKE_BUILD_TYPE=Release
   cmake --build ../build_gui -j8
   ```

5. Make a runnable folder: copy `netmd_wizard.exe`, run `windeployqt-qt5 --release netmd_wizard.exe`,
   copy `/ucrt64/lib/libnetmd++.dll` and every `/ucrt64/bin` DLL listed by `ldd netmd_wizard.exe`.
   Put `toolchain/*` and `ffmpeg/windows/ffmpeg.exe` into a `toolchain/` sub folder.
   **Don't** copy the DLLs from `toolchain/` next to the exe (older `libwinpthread-1.dll` → error `0xC0000139`).

## Track download helper (MD -> FLAC)

"Download tracks" runs `toolchain/md_download/md_download.js` with Node.js
(it uses netmd-exploits, the Web MiniDisc Pro homebrew download code).
To package it:

```
cd md_download && npm install --omit=dev
copy md_download.js, package.json and node_modules to <app>/toolchain/md_download/
copy node.exe (Node.js 20+) to <app>/toolchain/node.exe
```

Works on Sony portables supported by netmd-exploits (e.g. MZ-NE810, firmware S1.x).
Decks like the CMT-M373NT are not supported.
