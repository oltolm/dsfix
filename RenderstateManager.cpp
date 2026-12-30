#include "RenderstateManager.h"
#include "FPS.h"
#include "FXAA.h"
#include "GAUSS.h"
#include "SMAA/SMAA.h"
#include "SSAO.h"
#include "Settings.h"

#include <spdlog/spdlog.h>
#ifndef _MSC_VER
#include <dxerr9.h>
#endif
#include <wrl/client.h>

using namespace Microsoft;

namespace {
unsigned int getDOFResolution() {
  unsigned int setting = Settings::get().getActiveDOFOverrideResolution();
  return setting == 0 ? 360 : setting;
}

// the original DoF resolution is 512x360, i.e. not 16:9
unsigned int getDOFWidth() {
  unsigned int setting = Settings::get().getActiveDOFOverrideResolution();
  return setting == 0 ? 512 : setting * 16 / 9;
}

// Returns nullptr if the surface does not belong to a texture. That is the case
// for the multisampled render targets the game uses if its own anti-aliasing is
// enabled.
WRL::ComPtr<IDirect3DTexture9> getTexture(IDirect3DSurface9* surface) {
  WRL::ComPtr<IDirect3DTexture9> texture;
  HRESULT hr = surface->GetContainer(IID_PPV_ARGS(&texture));
  if (hr == E_NOINTERFACE)
    return nullptr;
  ThrowIfFailed(hr);
  return texture;
}

void logError(const wchar_t* what, const std::system_error& err) {
  spdlog::error(L"{}: {}", what, DXGetErrorString9W(err.code().value()));
}
} // namespace

RSManager::RSManager(IDirect3DDevice9* pDevice) : m_pDevice(pDevice) { onReset(); }

// The effects throw if they cannot be created. They are turned off in this case.

void RSManager::setupAA() {
  smaa = nullptr;
  fxaa = nullptr;
  auto aAQuality = Settings::get().getAAQuality();
  if (aAQuality == 0)
    return;
  unsigned int rw = Settings::get().getActiveRenderWidth();
  unsigned int rh = Settings::get().getActiveRenderHeight();
  try {
    if (Settings::get().getAAType() == "SMAA")
      smaa.reset(new SMAA(m_pDevice.Get(), rw, rh, static_cast<SMAA::Preset>(aAQuality - 1)));
    else
      fxaa.reset(new FXAA(m_pDevice.Get(), rw, rh, static_cast<FXAA::Quality>(aAQuality - 1)));
  } catch (const std::system_error& err) {
    logError(L"could not set up anti-aliasing", err);
  }
}

void RSManager::setupSSAO() {
  ssao = nullptr;
  auto strength = Settings::get().getSsaoStrength();
  if (strength == 0)
    return;
  SSAO::Type ssaoType;
  if (Settings::get().getSsaoType() == "VSSAO")
    ssaoType = SSAO::Type::VSSAO;
  else if (Settings::get().getSsaoType() == "VSSAO2")
    ssaoType = SSAO::Type::VSSAO2;
  else
    ssaoType = SSAO::Type::HBAO;
  try {
    ssao.reset(new SSAO(m_pDevice.Get(), Settings::get().getActiveRenderWidth(),
                        Settings::get().getActiveRenderHeight(), strength - 1, ssaoType));
  } catch (const std::system_error& err) {
    logError(L"could not set up SSAO", err);
  }
}

void RSManager::setupDoF() {
  gauss = nullptr;
  if (Settings::get().getDOFBlurAmount() == 0)
    return;
  try {
    gauss.reset(new GAUSS(m_pDevice.Get(), getDOFWidth(), getDOFResolution()));
  } catch (const std::system_error& err) {
    logError(L"could not set up DoF blur", err);
  }
}

void RSManager::onLostDevice() {
  smaa = nullptr;
  fxaa = nullptr;
  ssao = nullptr;
  gauss = nullptr;
  rgbaBuffer1Surf.Reset();
  rgbaBuffer1Tex.Reset();
  depthStencilSurf.Reset();
  zSurf.Reset();
  mainRT.Reset();
  prevVDecl.Reset();
  prevDepthStencilSurf.Reset();
  prevStateBlock.Reset();
  nrts = 0;
  mainRTuses = 0;
  doft = {};
}

void RSManager::onReset() {
  haveOcclusionScale = false;
  occlusionScale = 1;
  this->setupAA();
  this->setupSSAO();
  this->setupDoF();
  try {
    unsigned int rw = Settings::get().getActiveRenderWidth();
    unsigned int rh = Settings::get().getActiveRenderHeight();
    ThrowIfFailed(m_pDevice->CreateTexture(rw, rh, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8,
                                           D3DPOOL_DEFAULT, &rgbaBuffer1Tex, nullptr));
    ThrowIfFailed(rgbaBuffer1Tex->GetSurfaceLevel(0, &rgbaBuffer1Surf));
    ThrowIfFailed(m_pDevice->CreateDepthStencilSurface(rw, rh, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0,
                                                       FALSE, &depthStencilSurf, nullptr));
    ThrowIfFailed(m_pDevice->CreateStateBlock(D3DSBT_ALL, &prevStateBlock));
  } catch (const std::system_error& err) {
    spdlog::error(L"{}", DXGetErrorString9W(err.code().value()));
  }
}

HRESULT RSManager::redirectPresent(CONST RECT* pSourceRect, CONST RECT* pDestRect,
                                   HWND hDestWindowOverride, CONST RGNDATA* pDirtyRegion) noexcept {
  nrts = 0;
  doft = {0};
  mainRT = nullptr;
  mainRTuses = 0;
  zSurf = nullptr;
  frameTimeManagement();
  return m_pDevice->Present(pSourceRect, pDestRect, hDestWindowOverride, pDirtyRegion);
}

HRESULT RSManager::redirectSetRenderTarget(DWORD RenderTargetIndex,
                                           IDirect3DSurface9* pRenderTarget) noexcept {
  try {
    beforeSetRenderTarget(pRenderTarget);
  } catch (const std::system_error& err) {
    logError(L"SetRenderTarget", err);
  }
  // Always forward the call, even if an effect failed. Otherwise the game would
  // draw into the wrong render target.
  return m_pDevice->SetRenderTarget(RenderTargetIndex, pRenderTarget);
}

void RSManager::beforeSetRenderTarget(IDirect3DSurface9* pRenderTarget) {
  nrts++;
  if (nrts == 1) { /*we are switching to the RT that will be the main rendering
            target for this frame store it for later use*/
    mainRT = pRenderTarget;
    if (!haveOcclusionScale) {
      measureOcclusionScale();
    }
  }
  if (nrts == 11) { /*we are switching to the RT used to store the Z value in
            the 24 RGB bits (among other things) lets store it for later use*/
    zSurf = pRenderTarget;
  }
  if (mainRT && pRenderTarget == mainRT.Get()) {
    ++mainRTuses;
  }
  // we are switching away from the initial 3D-rendered image, do AA and SSAO
  if (mainRTuses == 2 && mainRT && zSurf && (ssao || smaa || fxaa)) {
    WRL::ComPtr<IDirect3DSurface9> oldRenderTarget;
    ThrowIfFailed(m_pDevice->GetRenderTarget(0, &oldRenderTarget));
    if (oldRenderTarget == mainRT) {
      auto tex = getTexture(oldRenderTarget.Get());
      // final renderbuffer has to be from texture, just making sure here
      if (tex) {
        // check size just to make even more sure
        D3DSURFACE_DESC desc;
        ThrowIfFailed(oldRenderTarget->GetDesc(&desc));
        if (desc.Width == Settings::get().getActiveRenderWidth() &&
            desc.Height == Settings::get().getActiveRenderHeight()) {
          auto zTex = getTexture(zSurf.Get());
          StateGuard guard(*this);
          ThrowIfFailed(m_pDevice->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE));
          ThrowIfFailed(m_pDevice->SetRenderState(D3DRS_CULLMODE, D3DCULL_CCW));
          ThrowIfFailed(m_pDevice->SetRenderState(
              D3DRS_COLORWRITEENABLE,
              D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE));
          // perform AA processing
          if (smaa || fxaa) {
            if (smaa)
              smaa->go(tex.Get(), tex.Get(), rgbaBuffer1Surf.Get(), SMAA::INPUT_COLOR);
            else
              fxaa->go(tex.Get(), rgbaBuffer1Surf.Get());
            ThrowIfFailed(m_pDevice->StretchRect(rgbaBuffer1Surf.Get(), nullptr,
                                                 oldRenderTarget.Get(), nullptr, D3DTEXF_NONE));
          }
          // perform SSAO
          if (ssao && zTex) {
            ssao->go(tex.Get(), zTex.Get(), rgbaBuffer1Surf.Get());
            ThrowIfFailed(m_pDevice->StretchRect(rgbaBuffer1Surf.Get(), nullptr,
                                                 oldRenderTarget.Get(), nullptr, D3DTEXF_NONE));
          }
        }
      }
    }
  }
  // DoF blur stuff
  if (gauss) {
    WRL::ComPtr<IDirect3DSurface9> oldRenderTarget;
    ThrowIfFailed(m_pDevice->GetRenderTarget(0, &oldRenderTarget));
    D3DSURFACE_DESC desc;
    ThrowIfFailed(oldRenderTarget->GetDesc(&desc));
    unsigned int dofIndex = isDof(desc.Width, desc.Height);
    if (dofIndex) {
      doft[dofIndex]++;
      if (dofIndex == 1 && doft[1] == 4) {
        auto oldRTtex = getTexture(oldRenderTarget.Get());
        if (oldRTtex) {
          StateGuard guard(*this);
          for (size_t i = 0; i < Settings::get().getDOFBlurAmount(); ++i)
            gauss->go(oldRTtex.Get(), oldRenderTarget.Get());
        }
      }
    }
  }
}

// Measure the occlusion query result of drawing a square of a known size.
// The result is affected by the rendering resolution which is
// known, but might also be affected by driver-enforced antialiasing.
// This result is used to scale the result of further occlusion
// queries into the expected range of values.
void RSManager::measureOcclusionScale() {
  static const D3DVERTEXELEMENT9 vertexElements[2] = {
      {0, 0, D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()};
  WRL::ComPtr<IDirect3DVertexDeclaration9> vertexDeclaration;
  WRL::ComPtr<ID3DXBuffer> errorBuffer;
  static const char vertexShaderSource[] =
      R"(vs_3_0
 dcl_position v0
 dcl_position o0
 mov o0, v0)";
  WRL::ComPtr<ID3DXBuffer> vertexShaderBuffer;
  WRL::ComPtr<IDirect3DVertexShader9> vertexShader;
  static const char pixelShaderSource[] = R"(ps_3_0
 def c0, 0, 0, 0, 0
 mov_pp oC0, c0.x)";
  WRL::ComPtr<ID3DXBuffer> pixelShaderBuffer;
  WRL::ComPtr<IDirect3DPixelShader9> pixelShader;
  WRL::ComPtr<IDirect3DQuery9> query;
  DWORD pixelsVisible = 0;
  haveOcclusionScale = true;
  float width = 24.0 / 1024;
  float height = 24.0 / 720;
  const float vertexData[4][3] = {
      {-width, -height, 0.5},
      {width, -height, 0.5},
      {width, height, 0.5},
      {-width, height, 0.5},
  };
  ThrowIfFailed(m_pDevice->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1, 0));
  ThrowIfFailed(m_pDevice->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE));
  ThrowIfFailed(m_pDevice->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL));
  ThrowIfFailed(m_pDevice->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE));
  ThrowIfFailed(m_pDevice->CreateVertexDeclaration(vertexElements, &vertexDeclaration));
  ThrowIfFailed(m_pDevice->SetVertexDeclaration(vertexDeclaration.Get()));
  ThrowIfFailed(::D3DXAssembleShader(vertexShaderSource, sizeof(vertexShaderSource), nullptr,
                                     nullptr, 0, &vertexShaderBuffer, &errorBuffer));
  ThrowIfFailed(m_pDevice->CreateVertexShader(
      static_cast<DWORD*>(vertexShaderBuffer->GetBufferPointer()), &vertexShader));
  ThrowIfFailed(m_pDevice->SetVertexShader(vertexShader.Get()));
  ThrowIfFailed(::D3DXAssembleShader(pixelShaderSource, sizeof(pixelShaderSource), nullptr, nullptr,
                                     0, &pixelShaderBuffer, &errorBuffer));
  ThrowIfFailed(m_pDevice->CreatePixelShader(
      static_cast<DWORD*>(pixelShaderBuffer->GetBufferPointer()), &pixelShader));
  ThrowIfFailed(m_pDevice->SetPixelShader(pixelShader.Get()));
  ThrowIfFailed(m_pDevice->CreateQuery(D3DQUERYTYPE_OCCLUSION, &query));
  // fails if the game has already begun a scene
  bool sceneBegun = SUCCEEDED(m_pDevice->BeginScene());
  ThrowIfFailed(query->Issue(D3DISSUE_BEGIN));
  ThrowIfFailed(
      m_pDevice->DrawPrimitiveUP(D3DPT_TRIANGLEFAN, 2, vertexData, sizeof(vertexData[0])));
  ThrowIfFailed(query->Issue(D3DISSUE_END));
  HRESULT hr;
  while ((hr = query->GetData(&pixelsVisible, sizeof(pixelsVisible), D3DGETDATA_FLUSH)) == S_FALSE)
    ;
  ThrowIfFailed(hr);
  occlusionScale = pixelsVisible == 0 ? 1 : pixelsVisible / 576.0;
  if (sceneBegun)
    ThrowIfFailed(m_pDevice->EndScene());
}

unsigned int RSManager::isDof(unsigned width, unsigned height) {
  unsigned int topWidth = getDOFWidth();
  unsigned int topHeight = getDOFResolution();
  if (width == topWidth && height == topHeight)
    return 1;
  if (width == topWidth / 2 && height == topHeight / 2)
    return 2;
  return 0;
}

RSManager::StateGuard::~StateGuard() {
  try {
    manager.restoreRenderState();
  } catch (const std::system_error& err) {
    logError(L"could not restore the render state", err);
  }
}

void RSManager::storeRenderState() {
  ThrowIfFailed(prevStateBlock->Capture());
  ThrowIfFailed(m_pDevice->GetVertexDeclaration(&prevVDecl));
  auto hr = m_pDevice->GetDepthStencilSurface(&prevDepthStencilSurf);
  if (hr != D3DERR_NOTFOUND)
    ThrowIfFailed(hr);
  ThrowIfFailed(m_pDevice->SetDepthStencilSurface(depthStencilSurf.Get()));
}

void RSManager::restoreRenderState() {
  if (prevVDecl)
    ThrowIfFailed(m_pDevice->SetVertexDeclaration(prevVDecl.Get()));
  ThrowIfFailed(
      m_pDevice->SetDepthStencilSurface(prevDepthStencilSurf.Get())); // also restore nullptr!
  ThrowIfFailed(prevStateBlock->Apply());
  // do not keep surfaces of the game alive, this would make Reset fail
  prevVDecl.Reset();
  prevDepthStencilSurf.Reset();
}

void RSManager::frameTimeManagement() {
  double renderTime = getElapsedTime() - lastPresentTime;
  // implement FPS cap
  if (Settings::get().getUnlockFPS()) {
    double desiredRenderTime = (1000.0 / Settings::get().getFPSLimit()) - 0.1;
    while (renderTime < desiredRenderTime) {
      ::SwitchToThread();
      renderTime = getElapsedTime() - lastPresentTime;
    }
  }
  double presentTime = getElapsedTime();
  averageFrameTime += (presentTime - lastPresentTime - averageFrameTime) * 0.05;
  lastPresentTime = presentTime;
}
