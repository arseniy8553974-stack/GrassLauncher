#include "zip.h"
#include "util.h"

#include "miniz.h"

#include <vector>
#include <algorithm>

namespace {
bool HasMetaInf(const std::wstring& path) {
    std::wstring lower = ToLower(path);
    return lower.rfind(L"meta-inf/", 0) == 0 || lower.find(L"/meta-inf/") != std::wstring::npos;
}

bool IsSafeRelativePath(const std::wstring& path) {
    if (path.empty()) return false;
    if (path[0] == L'\\' || path[0] == L'/') return false;
    if (path.size() >= 2 && path[1] == L':') return false;
    std::wstring part;
    for (wchar_t c : path) {
        if (c == L'\\' || c == L'/') {
            if (part == L"..") return false;
            part.clear();
        } else {
            part.push_back(c);
        }
    }
    return part != L"..";
}
}  // namespace

bool ExtractZip(const std::wstring& zipPath, const std::wstring& destDir, bool flatten,
                bool skipMetaInf, const std::function<void(int, int)>& onProgress,
                std::wstring& error) {
    std::vector<uint8_t> data;
    if (!ReadFileBytes(zipPath, data)) {
        error = L"Не удалось прочитать архив: " + zipPath;
        return false;
    }

    mz_zip_archive zip{};
    if (!mz_zip_reader_init_mem(&zip, data.data(), data.size(), 0)) {
        error = L"Повреждённый ZIP-архив: " + FileName(zipPath);
        return false;
    }

    mz_uint count = mz_zip_reader_get_num_files(&zip);
    bool ok = true;
    for (mz_uint i = 0; i < count && ok; ++i) {
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(&zip, i, &st)) {
            error = L"Ошибка чтения ZIP: " + FileName(zipPath);
            ok = false;
            break;
        }
        if (onProgress) onProgress((int)i + 1, (int)count);
        if (st.m_is_directory) continue;

        std::wstring name = ToWide(st.m_filename);
        if (name.empty()) continue;
        if (skipMetaInf && HasMetaInf(name)) continue;

        std::wstring relative;
        if (flatten) {
            relative = FileName(name);
            if (relative.empty()) continue;
        } else {
            for (wchar_t& c : name) if (c == L'/') c = L'\\';
            if (!IsSafeRelativePath(name)) continue;
            relative = name;
        }

        std::wstring dest = JoinPath(destDir, relative);
        if (!EnsureDir(PathDir(dest))) {
            error = L"Не удалось создать папку: " + PathDir(dest);
            ok = false;
            break;
        }

        size_t size = (size_t)st.m_uncomp_size;
        std::vector<uint8_t> file;
        file.resize(size);
        if (size > 0) {
            if (!mz_zip_reader_extract_to_mem(&zip, i, file.data(), size, 0)) {
                error = L"Не удалось распаковать: " + relative;
                ok = false;
                break;
            }
        }
        if (!WriteFileBytes(dest, file.data(), file.size())) {
            error = L"Не удалось записать файл: " + dest;
            ok = false;
            break;
        }
    }

    mz_zip_reader_end(&zip);
    return ok;
}
