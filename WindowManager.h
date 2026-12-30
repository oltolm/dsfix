#pragma once
#include <Windows.h>

class WindowManager {
  static WindowManager instance;

public:
  static WindowManager& get() { return instance; }

  WindowManager() {}

  // whether the foreground window belongs to the game
  static bool isGameActive();

  void toggleCursorCapture();
  void toggleCursorVisibility();
  void toggleBorderlessFullscreen();
};
