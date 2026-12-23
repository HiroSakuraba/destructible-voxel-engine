# procedural-fire attribution

DVE's physical fire mode (`GridFluidSettings::physicalFire` in `src/grid_fluid.cpp`), its blackbody
table (`src/render/blackbody.cpp`) and the idea of lighting the scene from the flame volume follow
the model of Leon Lin's **procedural-fire**, a WebGPU campfire. DVE's code is a new C++
implementation on its own MAC-grid solver; the combustion rules, several constants (air/fuel ratio,
expansion share, soot oxidation and cooling form) and the camera white balance come from there.
Not carried over: gas age and the blue flame base, sparks, sound, and the renderer.

Upstream licence:

MIT License

Copyright (c) 2026 Leon Lin

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
