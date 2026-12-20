# DirectX bindings

These declarations come from [Trame](https://github.com/sachahjkl/trame/tree/4d85751fbdb1a12aa0c94867fb329d32934c42b4/vendor/directx)
under the [MIT license](LICENSE). See [third-party notices](LICENSE.third-party)
for the original bindings. Formula adds documentation and examples to the blob and DXGI declarations.
The extended adapter flags follow the masks in the Windows SDK header `dxgi1_6.h`.
DXGI shared resource names use the Windows `LPCWSTR` type from `dxgi1_2.h`.

Only the D3D12, DXGI and shared blob declarations are needed. The driver loads
compiled shaders and uses the system DLLs. It needs no shader compiler or SDK.
