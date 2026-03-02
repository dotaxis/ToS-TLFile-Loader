// ============================================================
// dinput8.dll proxy — runtime forwarding via LoadLibrary
//
// Loads the real dinput8.dll from the system directory and
// forwards all exports to it. This approach works reliably
// under both native Windows and Wine/Proton.
// ============================================================

#include <Windows.h>


// Real DLL handle and function pointers
static HMODULE g_realDinput8 = nullptr;

// DirectInput8Create signature (from dinput.h, simplified)
typedef HRESULT(WINAPI* PFN_DirectInput8Create)(
    HINSTANCE hinst, DWORD dwVersion, const IID& riidltf, void** ppvOut, IUnknown* punkOuter);
typedef HRESULT(WINAPI* PFN_DllCanUnloadNow)();
typedef HRESULT(WINAPI* PFN_DllGetClassObject)(const CLSID& rclsid, const IID& riid, void** ppv);
typedef HRESULT(WINAPI* PFN_DllRegisterServer)();
typedef HRESULT(WINAPI* PFN_DllUnregisterServer)();

static PFN_DirectInput8Create  g_pDirectInput8Create  = nullptr;
static PFN_DllCanUnloadNow     g_pDllCanUnloadNow     = nullptr;
static PFN_DllGetClassObject   g_pDllGetClassObject   = nullptr;
static PFN_DllRegisterServer   g_pDllRegisterServer   = nullptr;
static PFN_DllUnregisterServer g_pDllUnregisterServer = nullptr;

// Load real dinput8.dll and get function pointers
static void LoadRealDinput8()
{
    if (g_realDinput8)
        return;

    char sysDir[MAX_PATH];
    GetSystemDirectoryA(sysDir, MAX_PATH);

    char path[MAX_PATH];
    wsprintfA(path, "%s\\dinput8.dll", sysDir);

    g_realDinput8 = LoadLibraryA(path);
    if (!g_realDinput8)
        return;

    g_pDirectInput8Create  = (PFN_DirectInput8Create) GetProcAddress(g_realDinput8, "DirectInput8Create");
    g_pDllCanUnloadNow     = (PFN_DllCanUnloadNow)    GetProcAddress(g_realDinput8, "DllCanUnloadNow");
    g_pDllGetClassObject   = (PFN_DllGetClassObject)   GetProcAddress(g_realDinput8, "DllGetClassObject");
    g_pDllRegisterServer   = (PFN_DllRegisterServer)   GetProcAddress(g_realDinput8, "DllRegisterServer");
    g_pDllUnregisterServer = (PFN_DllUnregisterServer) GetProcAddress(g_realDinput8, "DllUnregisterServer");
}

// Exported proxy functions (dinput8.def)
extern "C" {

HRESULT WINAPI proxy_DirectInput8Create(
    HINSTANCE hinst, DWORD dwVersion, const IID& riidltf, void** ppvOut, IUnknown* punkOuter)
{
    LoadRealDinput8();
    if (g_pDirectInput8Create)
        return g_pDirectInput8Create(hinst, dwVersion, riidltf, ppvOut, punkOuter);
    return E_FAIL;
}

HRESULT WINAPI proxy_DllCanUnloadNow()
{
    LoadRealDinput8();
    if (g_pDllCanUnloadNow)
        return g_pDllCanUnloadNow();
    return S_FALSE;
}

HRESULT WINAPI proxy_DllGetClassObject(const CLSID& rclsid, const IID& riid, void** ppv)
{
    LoadRealDinput8();
    if (g_pDllGetClassObject)
        return g_pDllGetClassObject(rclsid, riid, ppv);
    return CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT WINAPI proxy_DllRegisterServer()
{
    LoadRealDinput8();
    if (g_pDllRegisterServer)
        return g_pDllRegisterServer();
    return E_FAIL;
}

HRESULT WINAPI proxy_DllUnregisterServer()
{
    LoadRealDinput8();
    if (g_pDllUnregisterServer)
        return g_pDllUnregisterServer();
    return E_FAIL;
}

}
