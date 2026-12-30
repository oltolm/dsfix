#include "version.h"
#define _CRT_SECURE_CPP_OVERLOAD_STANDARD_NAMES 1
#include "main.h"
#include "Detouring.h"
#include "FPS.h"
#include "Settings.h"
#include "util.h"
#include "dinput.h"
#include "ui.h"
#include "RenderstateManager.h"
#include "d3d9int.h"
#include "d3d9dev.h"

#include <filesystem>
#include <memory>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/spdlog.h>
#include <windows.h>

namespace fs = std::filesystem;

HMODULE g_hDll;
static HANDLE s_initialized;

void waitForInitialization() { ::WaitForSingleObject(s_initialized, INFINITE); }

static void setupLogger() {
  std::shared_ptr<spdlog::logger> logger;
  try {
    logger = spdlog::basic_logger_mt("dsfix", GetModuleDirectoryPath() / L"dsfix.log", true);
  } catch (const spdlog::spdlog_ex&) {
    // the directory of the game may be write protected
    logger = std::make_shared<spdlog::logger>("dsfix");
  }
  spdlog::set_default_logger(logger);
}

void loadOriginalDinput8dll() {
  fs::path dinput8Filename = GetSystemDirectoryPath() / L"dinput8.dll";
  HMODULE hMod = ::LoadLibraryW(dinput8Filename.c_str());
  if (!hMod) {
    spdlog::debug(L"Could not load original dinput8.dll");
    spdlog::debug(L"ABORTING.");
    std::exit(1);
  }
  oDirectInput8Create = (decltype(DirectInput8Create)*)::GetProcAddress(hMod, "DirectInput8Create");
}

void onDllProcessAttach() {
  setupLogger();
  spdlog::set_level(spdlog::level::debug);
  Settings::get().load();
  Settings::get().report();
  loadOriginalDinput8dll();
  startDetour();
  spdlog::set_level(static_cast<spdlog::level::level_enum>(Settings::get().getLogLevel()));
  spdlog::info("===== start DSfix {} = fn: {}", DSFIX_VERSION, GetModuleFileNamePath(nullptr).string());
  if (Settings::get().getSkipIntro())
    ApplyDS1Patches();
}

void onDllProcessDetach() {
  spdlog::info("shutting down");
  Settings::get().shutdown();
  removeFPSHook();
  endDetour();
}

// here the dependency injection (DI) happens
void onD3DCreateDevice() {
  static bool s_initialized = false;
  if (s_initialized)
    return;

  RSManager* pRSManager = new RSManager(g_pDevice->getDevice());
  g_pDevice->setRSManager(pRSManager);
  Ui* pUi = new Ui(g_pDevice, pRSManager);
  g_pDevice->setUi(pUi);

  initFPSTimer();
  if (Settings::get().getUnlockFPS())
    applyFPSPatch();
  s_initialized = true;
  spdlog::debug("onDirect3D9Create finished");
}

DWORD WINAPI ThreadProc(LPVOID lpThreadParameter) {
  onDllProcessAttach();
  ::SetEvent(s_initialized);
  return ERROR_SUCCESS;
}

BOOL WINAPI DllMain(HMODULE hDll, DWORD dwReason, PVOID pvReserved) {
  if (dwReason == DLL_PROCESS_ATTACH) {
    g_hDll = hDll;
    ::DisableThreadLibraryCalls(hDll);
    s_initialized = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE thread = ::CreateThread(nullptr, 0, ThreadProc, nullptr, 0, nullptr);
    if (!s_initialized || !thread)
      return FALSE;
    ::CloseHandle(thread);
  } else if (dwReason == DLL_PROCESS_DETACH) {
    // onDllProcessDetach();
  }
  return TRUE;
}
