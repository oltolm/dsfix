#include "d3d9query.h"

hkIDirect3DQuery9::hkIDirect3DQuery9(IDirect3DQuery9* pIDirect3DQuery9, hkIDirect3DDevice9* pDevice)
    : m_device(pDevice) {
  m_pD3Dquery.Attach(pIDirect3DQuery9);
}

HRESULT COM_DECLSPEC_NOTHROW APIENTRY hkIDirect3DQuery9::QueryInterface(REFIID riid, void** ppvObj) {
  if (!ppvObj)
    return E_POINTER;
  if (riid == IID_IUnknown || riid == IID_IDirect3DQuery9) {
    *ppvObj = this;
    AddRef();
    return S_OK;
  }
  return m_pD3Dquery->QueryInterface(riid, ppvObj);
}

ULONG COM_DECLSPEC_NOTHROW APIENTRY hkIDirect3DQuery9::AddRef() { return ::InterlockedIncrement(&m_refCount); }

ULONG COM_DECLSPEC_NOTHROW APIENTRY hkIDirect3DQuery9::Release() {
  ULONG count = ::InterlockedDecrement(&m_refCount);
  if (count == 0)
    delete this;
  return count;
}

HRESULT COM_DECLSPEC_NOTHROW APIENTRY hkIDirect3DQuery9::GetDevice(IDirect3DDevice9** ppDevice) {
  if (!ppDevice)
    return D3DERR_INVALIDCALL;
  *ppDevice = m_device;
  m_device->AddRef();
  return D3D_OK;
}

D3DQUERYTYPE COM_DECLSPEC_NOTHROW APIENTRY hkIDirect3DQuery9::GetType() { return m_pD3Dquery->GetType(); }

DWORD COM_DECLSPEC_NOTHROW APIENTRY hkIDirect3DQuery9::GetDataSize() { return m_pD3Dquery->GetDataSize(); }

HRESULT COM_DECLSPEC_NOTHROW APIENTRY hkIDirect3DQuery9::Issue(DWORD dwIssueFlags) {
  return m_pD3Dquery->Issue(dwIssueFlags);
}

HRESULT COM_DECLSPEC_NOTHROW APIENTRY hkIDirect3DQuery9::GetData(void* pData, DWORD dwSize, DWORD dwGetDataFlags) {
  auto result = m_pD3Dquery->GetData(pData, dwSize, dwGetDataFlags);
  if (result == S_OK && pData) {
    auto pixelsDrawn = static_cast<DWORD*>(pData);
    *pixelsDrawn = static_cast<DWORD>(*pixelsDrawn / m_device->getOcclusionScale());
  }
  return result;
}
