#pragma once
#include <array>
#include <cstdint>
#include <d3d9.h>

// Remembers the sampler and render states last sent to the device so that
// redundant calls can be dropped. The game sets all states of all samplers
// before every draw call; in Demon Ruins that is over 20000 SetSamplerState
// calls per frame, about 99% of which change nothing.
//
// invalidate() has to be called whenever states may have been changed without
// going through the cache, e.g. by applying a state block.
class StateCache {
  struct Entry {
    DWORD value = 0;
    std::uint32_t generation = 0; // valid only if equal to m_generation
  };
  static constexpr DWORD SAMPLERS = 16 + 4; // pixel + vertex texture samplers
  static constexpr DWORD SAMPLER_STATES = D3DSAMP_DMAPOFFSET + 1;
  static constexpr DWORD RENDER_STATES = D3DRS_BLENDOPALPHA + 1;

  std::array<std::array<Entry, SAMPLER_STATES>, SAMPLERS> m_samplerStates;
  std::array<Entry, RENDER_STATES> m_renderStates;
  std::uint32_t m_generation = 1;
  bool m_recording = false;

  Entry* samplerEntry(DWORD sampler, D3DSAMPLERSTATETYPE type) {
    if (sampler >= D3DVERTEXTEXTURESAMPLER0 && sampler <= D3DVERTEXTEXTURESAMPLER3)
      sampler = sampler - D3DVERTEXTEXTURESAMPLER0 + 16;
    else if (sampler >= 16)
      return nullptr;
    if (static_cast<DWORD>(type) >= SAMPLER_STATES)
      return nullptr;
    return &m_samplerStates[sampler][type];
  }

  Entry* renderEntry(D3DRENDERSTATETYPE state) {
    // Drivers give magic values of these states side effects (RESZ, ATOC, ...)
    if (static_cast<DWORD>(state) >= RENDER_STATES || state == D3DRS_POINTSIZE ||
        state == D3DRS_ADAPTIVETESS_X || state == D3DRS_ADAPTIVETESS_Y)
      return nullptr;
    return &m_renderStates[state];
  }

  template <typename F> HRESULT set(Entry* entry, DWORD value, F&& forward) {
    // while a state block is recorded calls do not change the device state
    if (!entry || m_recording)
      return forward();
    if (entry->generation == m_generation && entry->value == value)
      return D3D_OK;
    HRESULT hr = forward();
    entry->value = value;
    entry->generation = SUCCEEDED(hr) ? m_generation : 0;
    return hr;
  }

public:
  HRESULT setSamplerState(IDirect3DDevice9* device, DWORD sampler, D3DSAMPLERSTATETYPE type,
                          DWORD value) {
    return set(samplerEntry(sampler, type), value,
               [=] { return device->SetSamplerState(sampler, type, value); });
  }

  HRESULT setRenderState(IDirect3DDevice9* device, D3DRENDERSTATETYPE state, DWORD value) {
    return set(renderEntry(state), value, [=] { return device->SetRenderState(state, value); });
  }

  void invalidate() {
    if (++m_generation == 0) {
      m_samplerStates = {};
      m_renderStates = {};
      m_generation = 1;
    }
  }

  void setRecording(bool recording) { m_recording = recording; }
};
