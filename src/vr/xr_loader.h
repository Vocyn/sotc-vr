// Finds OpenXR on Windows without shipping a loader DLL.
//
// 1. SOTC_VR_LOADER=<path to an openxr_loader.dll>, or an openxr_loader.dll beside the exe: Khronos' loader, with
//    API layers. Its xrGetInstanceProcAddr is used as is.
// 2. Otherwise the active runtime itself: XR_RUNTIME_JSON, or the registry's ActiveRuntime
//    (HKLM\SOFTWARE\Khronos\OpenXR\1), its manifest's library_path loaded and asked for its own
//    xrGetInstanceProcAddr through xrNegotiateLoaderRuntimeInterface, as the loader does. No API layers this way.
//
// Part of the Shadow of the Colossus VR mod (GPL-3.0).
#pragma once

#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <openxr/openxr.h>

namespace xr_loader
{
    // The loader and runtime negotiation structures (openxr_loader_negotiation.h in newer SDKs; the layout is fixed).
    struct NegotiateLoaderInfo
    {
        uint32_t structType; // 1 = loader info
        uint32_t structVersion;
        size_t structSize;
        uint32_t minInterfaceVersion, maxInterfaceVersion;
        XrVersion minApiVersion, maxApiVersion;
    };
    struct NegotiateRuntimeRequest
    {
        uint32_t structType; // 3 = runtime request
        uint32_t structVersion;
        size_t structSize;
        uint32_t runtimeInterfaceVersion;
        XrVersion runtimeApiVersion;
        PFN_xrGetInstanceProcAddr getInstanceProcAddr;
    };

    inline std::wstring widen(const std::string &s)
    {
        if (s.empty())
            return {};
        const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        std::wstring w(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
        return w;
    }
    inline std::string narrow(const std::wstring &w)
    {
        if (w.empty())
            return {};
        const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
        std::string s(static_cast<size_t>(n), '\0');
        WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
        return s;
    }

    // The value of "key" in a small JSON text (a string value; the usual escapes).
    inline bool jsonString(const std::string &text, const char *key, std::string &out)
    {
        const std::string quoted = std::string("\"") + key + "\"";
        size_t at = text.find(quoted);
        if (at == std::string::npos)
            return false;
        at = text.find(':', at + quoted.size());
        if (at == std::string::npos)
            return false;
        at = text.find('"', at);
        if (at == std::string::npos)
            return false;
        out.clear();
        for (++at; at < text.size() && text[at] != '"'; ++at)
        {
            if (text[at] == '\\' && at + 1 < text.size())
            {
                const char c = text[++at];
                out += c == 'n' ? '\n' : c == 't' ? '\t' : c; // \\ \/ \" as themselves
            }
            else
                out += text[at];
        }
        return at < text.size();
    }

    inline std::string activeRuntimeManifest()
    {
        if (const char *env = std::getenv("XR_RUNTIME_JSON"); env && *env)
            return env;
        wchar_t value[1024];
        DWORD size = sizeof value;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Khronos\\OpenXR\\1", L"ActiveRuntime", RRF_RT_REG_SZ, nullptr, value, &size) == ERROR_SUCCESS)
            return narrow(value);
        return {};
    }

    // xrGetInstanceProcAddr, or null with `how` saying why; on success `how` names what was loaded.
    inline PFN_xrGetInstanceProcAddr load(std::string &how)
    {
        // 1. Khronos' loader, when the player put one there.
        std::wstring loaderPath;
        if (const char *env = std::getenv("SOTC_VR_LOADER"); env && *env)
            loaderPath = widen(env);
        else
        {
            wchar_t exe[MAX_PATH];
            const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
            std::wstring dir(exe, n);
            const size_t slash = dir.find_last_of(L"\\/");
            dir = slash == std::wstring::npos ? L"." : dir.substr(0, slash);
            const std::wstring beside = dir + L"\\openxr_loader.dll";
            if (GetFileAttributesW(beside.c_str()) != INVALID_FILE_ATTRIBUTES)
                loaderPath = beside;
        }
        if (!loaderPath.empty())
        {
            if (HMODULE lib = LoadLibraryExW(loaderPath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH))
            {
                if (auto fn = reinterpret_cast<PFN_xrGetInstanceProcAddr>(reinterpret_cast<void *>(GetProcAddress(lib, "xrGetInstanceProcAddr"))))
                {
                    how = "Khronos loader " + narrow(loaderPath);
                    return fn;
                }
                how = narrow(loaderPath) + " has no xrGetInstanceProcAddr";
                return nullptr;
            }
            how = "could not load " + narrow(loaderPath) + " (error " + std::to_string(GetLastError()) + ")";
            return nullptr;
        }
        // 2. The active runtime, directly.
        const std::string manifest = activeRuntimeManifest();
        if (manifest.empty())
        {
            how = "no active OpenXR runtime (no XR_RUNTIME_JSON and no ActiveRuntime in the registry)";
            return nullptr;
        }
        std::string text;
        if (FILE *f = _wfopen(widen(manifest).c_str(), L"rb"))
        {
            char buffer[4096];
            size_t got;
            while ((got = std::fread(buffer, 1, sizeof buffer, f)) > 0)
                text.append(buffer, got);
            std::fclose(f);
        }
        std::string library, name;
        if (!jsonString(text, "library_path", library))
        {
            how = "no library_path in " + manifest;
            return nullptr;
        }
        jsonString(text, "name", name);
        std::wstring path = widen(library);
        const bool absolute = path.size() > 2 && (path[1] == L':' || (path[0] == L'\\' && path[1] == L'\\'));
        if (!absolute)
        {
            std::wstring dir = widen(manifest);
            const size_t slash = dir.find_last_of(L"\\/");
            dir = slash == std::wstring::npos ? L"." : dir.substr(0, slash);
            path = dir + L"\\" + path;
        }
        wchar_t full[1024];
        if (GetFullPathNameW(path.c_str(), 1024, full, nullptr))
            path = full;
        HMODULE lib = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!lib)
        {
            how = "could not load the runtime " + narrow(path) + " (error " + std::to_string(GetLastError()) + ")";
            return nullptr;
        }
        using Negotiate = XrResult(XRAPI_CALL *)(const NegotiateLoaderInfo *, NegotiateRuntimeRequest *);
        const auto negotiate = reinterpret_cast<Negotiate>(reinterpret_cast<void *>(GetProcAddress(lib, "xrNegotiateLoaderRuntimeInterface")));
        if (!negotiate)
        {
            how = narrow(path) + " has no xrNegotiateLoaderRuntimeInterface";
            return nullptr;
        }
        NegotiateLoaderInfo info{};
        info.structType = 1;
        info.structVersion = 1;
        info.structSize = sizeof info;
        info.minInterfaceVersion = 1;
        info.maxInterfaceVersion = 1;
        info.minApiVersion = XR_MAKE_VERSION(1, 0, 0);
        info.maxApiVersion = XR_MAKE_VERSION(1, 0x3ff, 0xfff);
        NegotiateRuntimeRequest request{};
        request.structType = 3;
        request.structVersion = 1;
        request.structSize = sizeof request;
        const XrResult result = negotiate(&info, &request);
        if (XR_FAILED(result) || !request.getInstanceProcAddr)
        {
            how = "the runtime " + narrow(path) + " refused the negotiation (" + std::to_string(result) + ")";
            return nullptr;
        }
        how = "runtime " + (name.empty() ? std::string("?") : name) + " (" + narrow(path) + "), loaded directly";
        return request.getInstanceProcAddr;
    }
}
