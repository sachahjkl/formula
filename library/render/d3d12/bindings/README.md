# DirectX bindings

These declarations come from [Trame](https://github.com/sachahjkl/trame/tree/4d85751fbdb1a12aa0c94867fb329d32934c42b4/vendor/directx)
under the [MIT license](LICENSE). See [third-party notices](LICENSE.third-party)
for the original bindings. Formula adds documentation and examples to the bindings.
The Direct3D debug identifier uses the spelling from the SDK header `d3d12sdklayers.h`.
The Direct3D 12 bindings cover a subset of the SDK. Byte-offset views and enumeration
limits follow [DirectX-Headers 656fef2c](https://github.com/microsoft/DirectX-Headers/tree/656fef2c2310bf41060741887713670718917655/include/directx).
Use `FEATURE_DATA_OPTIONS9.WaveMMATier` to check wave matrix support.
The extended adapter flags follow the masks in the Windows SDK header `dxgi1_6.h`.
DXGI shared resource names use the Windows `LPCWSTR` type from `dxgi1_2.h`.

Only the D3D12, DXGI and shared blob declarations are needed. The driver loads
compiled shaders and uses the system DLLs. It needs no shader compiler or SDK.
