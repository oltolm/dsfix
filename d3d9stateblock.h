#pragma once
#include "StateCache.h"
#include <d3d9.h>
#include <wrl/client.h>

// Applying a state block changes device states behind the back of the
// StateCache, so it has to be told about it.
class hkIDirect3DStateBlock9 final : public IDirect3DStateBlock9 {
  Microsoft::WRL::ComPtr<IDirect3DStateBlock9> m_pStateBlock;
  IDirect3DDevice9* m_pDevice; // the hooked device
  StateCache& m_stateCache;    // owned by the device, which outlives its state blocks
  LONG m_refCount = 1;

public:
  // takes ownership of the reference to pStateBlock
  hkIDirect3DStateBlock9(IDirect3DStateBlock9* pStateBlock, IDirect3DDevice9* pDevice,
                         StateCache& stateCache)
      : m_pDevice(pDevice), m_stateCache(stateCache) {
    m_pStateBlock.Attach(pStateBlock);
  }
  virtual ~hkIDirect3DStateBlock9() = default;

  STDMETHOD(QueryInterface)(REFIID riid, void** ppvObj) {
    if (!ppvObj)
      return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IDirect3DStateBlock9) {
      *ppvObj = this;
      AddRef();
      return S_OK;
    }
    return m_pStateBlock->QueryInterface(riid, ppvObj);
  }
  STDMETHOD_(ULONG, AddRef)() { return ::InterlockedIncrement(&m_refCount); }
  STDMETHOD_(ULONG, Release)() {
    ULONG count = ::InterlockedDecrement(&m_refCount);
    if (count == 0)
      delete this;
    return count;
  }
  STDMETHOD(GetDevice)(IDirect3DDevice9** ppDevice) {
    if (!ppDevice)
      return D3DERR_INVALIDCALL;
    *ppDevice = m_pDevice;
    m_pDevice->AddRef();
    return D3D_OK;
  }
  STDMETHOD(Capture)() { return m_pStateBlock->Capture(); }
  STDMETHOD(Apply)() {
    HRESULT hr = m_pStateBlock->Apply();
    m_stateCache.invalidate();
    return hr;
  }
};
