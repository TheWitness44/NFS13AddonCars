#include "common.hpp"

#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <mutex>

#include "third_party/miniz/miniz.h"

bool ReadWholeFile(const fs::path& path, Bytes& out)
{
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f)
        return false;
    const auto size = static_cast<size_t>(f.tellg());
    out.resize(size);
    f.seekg(0);
    return size == 0 || static_cast<bool>(f.read(reinterpret_cast<char*>(out.data()), size));
}

bool WriteWholeFile(const fs::path& path, const Bytes& data)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    fs::path tmp = path;
    tmp += L".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f)
            return false;
        if (!data.empty() && !f.write(reinterpret_cast<const char*>(data.data()), data.size()))
            return false;
    }
    fs::rename(tmp, path, ec);
    if (ec) {
        fs::remove(path, ec);
        fs::rename(tmp, path, ec);
    }
    return !ec;
}

u32 Crc32(const void* data, size_t len)
{
    return static_cast<u32>(mz_crc32(MZ_CRC32_INIT, static_cast<const unsigned char*>(data), len));
}

std::string Lower(std::string s)
{
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return s;
}

std::string Fmt(const char* fmt, ...)
{
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return buf;
}

namespace {
FILE* g_log = nullptr;
std::mutex g_logMtx;
}

void LogOpen(const fs::path& path, bool append)
{
    std::lock_guard<std::mutex> lk(g_logMtx);
    if (g_log)
        fclose(g_log);
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    g_log = _wfopen(path.c_str(), append ? L"a" : L"w");
}

void Log(const char* fmt, ...)
{
    char buf[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    std::lock_guard<std::mutex> lk(g_logMtx);
    if (g_log) {
        fprintf(g_log, "%s\n", buf);
        fflush(g_log);
    } else {
        printf("%s\n", buf);
    }
}

void LogClose()
{
    std::lock_guard<std::mutex> lk(g_logMtx);
    if (g_log)
        fclose(g_log);
    g_log = nullptr;
}

static std::string Trim(const std::string& s)
{
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
        return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

bool Ini::Load(const fs::path& path)
{
    Bytes raw;
    if (!ReadWholeFile(path, raw))
        return false;
    std::string text(raw.begin(), raw.end());
    if (text.size() >= 3 && static_cast<u8>(text[0]) == 0xEF && static_cast<u8>(text[1]) == 0xBB && static_cast<u8>(text[2]) == 0xBF)
        text = text.substr(3);
    std::string section;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos)
            end = text.size();
        std::string line = Trim(text.substr(pos, end - pos));
        pos = end + 1;
        if (line.empty() || line[0] == ';' || line[0] == '#')
            continue;
        if (line[0] == '[') {
            size_t close = line.find(']');
            section = Lower(Trim(line.substr(1, close == std::string::npos ? std::string::npos : close - 1)));
            ordered.push_back({section, {}});
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string key = Trim(line.substr(0, eq));
        std::string value = line.substr(eq + 1);
        // an inline comment needs a space before the ';'
        for (size_t i = 1; i < value.size(); ++i)
            if (value[i] == ';' && (value[i - 1] == ' ' || value[i - 1] == '\t')) {
                value = value.substr(0, i);
                break;
            }
        value = Trim(value);
        sections[section][key] = value;
        if (ordered.empty() || ordered.back().first != section)
            ordered.push_back({section, {}});
        ordered.back().second.push_back({key, value});
    }
    return true;
}

bool Ini::Has(const std::string& sec, const std::string& key) const
{
    auto s = sections.find(Lower(sec));
    return s != sections.end() && s->second.count(key) != 0;
}

std::string Ini::Get(const std::string& sec, const std::string& key, const std::string& def) const
{
    auto s = sections.find(Lower(sec));
    if (s == sections.end())
        return def;
    auto k = s->second.find(key);
    return k == s->second.end() ? def : k->second;
}
