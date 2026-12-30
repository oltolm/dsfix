#pragma once
#include <string>

class Settings {
  static Settings instance;
  bool initialized = false;
#define SETTING(_type, _var, _inistring, _defaultval)                                              \
private:                                                                                           \
  _type _var = _defaultval;                                                                        \
                                                                                                   \
public:                                                                                            \
  _type get##_var() const { return _var; };                                                        \
  void set##_var(_type _var) { this->_var = _var; };
#include "Settings.inc"
#undef SETTING

private:
  // Resolutions the textures of the game were created with. Changing the
  // settings above at runtime only takes effect after a restart.
  unsigned int activeRenderWidth = RenderWidth;
  unsigned int activeRenderHeight = RenderHeight;
  unsigned int activeDOFOverrideResolution = DOFOverrideResolution;

  void sanitize();

public:
  unsigned int getActiveRenderWidth() const { return activeRenderWidth; }
  unsigned int getActiveRenderHeight() const { return activeRenderHeight; }
  unsigned int getActiveDOFOverrideResolution() const { return activeDOFOverrideResolution; }

  static Settings& get() { return instance; }

  void load();
  void save();
  void report();
  void init();
  void shutdown();
  Settings() = default;
};
