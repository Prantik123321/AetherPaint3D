# Third-party components and runtime dependencies

| Component | Use | Licence |
|---|---|---|
| Qt 6 (qtbase) | UI, OpenGL wrapper | LGPL-3.0 (or commercial) |
| Assimp | Model import and export | BSD-3-Clause |
| GLM | Math | MIT |
| stb | Image IO, zlib | MIT or public domain |

vcpkg pulls in further transitive libraries. `package.ps1` copies each licence
file into the ZIP's `licenses/` folder.

**Static Qt and the LGPL.** Distributing a statically linked Qt application under the
LGPL requires letting recipients relink it against a modified Qt. Publishing this
source and its build scripts satisfies that. If you distribute a closed-source build,
you must provide relinkable object files, link Qt dynamically, or buy a Qt licence.
This is not legal advice.

**Runtime dependencies.** The intended Windows build imports only Windows system DLLs.
The exact list is produced by CI in `dependency-report.txt`; it does not exist until
the workflow has run. An OpenGL 3.3 graphics driver is needed for the 3D viewport.

No HDRI or texture assets are bundled: environments are generated in code.
