# Third-party components (not bundled)

- ONNX Runtime: MIT, https://github.com/microsoft/onnxruntime (use official CPU SDK, preserve its license and notices).
- The Sleuth Kit 4.12.x: licenças variadas por componente (incluindo CPL/IPL e termos de terceiros); https://github.com/sleuthkit/sleuthkit. Não incluído; auditar compatibilidade GPL antes de distribuir binários vinculados, especialmente conforme a configuração.
- libarchive: BSD-style licenses, https://github.com/libarchive/libarchive (vcpkg dependencies have their own terms).
- Falconsai/nsfw_image_detection: repository declares Apache-2.0, https://huggingface.co/Falconsai/nsfw_image_detection. No weights included; verify exact revision and terms before redistributing.
- Windows SDK, WIC, BCrypt, Common Controls and Microsoft Visual C++ runtime: Microsoft terms. Use official redistributable files as permitted.
- Developer model conversion uses PyTorch, Transformers, ONNX, ONNX Runtime, NumPy and Pillow; these are not runtime requirements of the C application.

Before distributing binaries, retain the license notices of all actual dependency versions and supply corresponding source and build scripts as required by applicable licenses. This file is a checklist, not a completed license audit.


## PDFium
- Build selecionada: chromium/8086 (157.0.8086.0), Windows x64 sem V8, bblanchon/pdfium-binaries.
- https://github.com/bblanchon/pdfium-binaries/releases/tag/chromium%2F8086
- https://pdfium.googlesource.com/pdfium/
- Licenças BSD e componentes de terceiros; preservar os avisos da distribuição e auditar a compatibilidade antes de redistribuir.

## Windows Portable Devices (WPD)
- API, headers, PortableDeviceGuids.lib e WRL: Windows SDK da Microsoft, termos próprios; componentes de sistema e drivers do Windows. Nenhum driver de terceiros é redistribuído nesta versão.

## libudfread
- VideoLAN libudfread 1.2.0 (LGPL-2.1-or-later), https://code.videolan.org/videolan/libudfread. Obtida via vcpkg, biblioteca dinâmica; preservar avisos, disponibilizar código correspondente e permitir substituição conforme licença.

- SDL2 (zlib license): optional-window playback and audio output; built from the pinned vcpkg port. DirectML optional runtime: retain Microsoft NuGet license and notices.
