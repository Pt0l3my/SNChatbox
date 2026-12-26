// SNChatbox: the UI host in use (Magelight UI) and where the page is.

#include "SNChatbox.h"

namespace Hosts
{
    namespace
    {
        Host* g_host = nullptr;
    }

    Host* Get() { return g_host; }
    void Set(Host* host) { g_host = host; }

    // The page, in Magelight's own tree (Data/Magelight/SNChatbox), where Magelight serves it and its pictures.
    std::string PagePathAbsolute()
    {
        wchar_t buf[MAX_PATH]{};
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        const auto p = std::filesystem::path(buf).parent_path() / L"Data" / L"Magelight" / L"SNChatbox" / L"index.html";
        const auto u8 = p.u8string();
        return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
    }
}
