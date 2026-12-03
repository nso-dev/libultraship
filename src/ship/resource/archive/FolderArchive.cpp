#pragma once

#undef _DLL

#include "ship/resource/archive/FolderArchive.h"

#include "ship/Context.h"
#include "spdlog/spdlog.h"
#include "ship/utils/filesystemtools/FileHelper.h"
#include "ship/resource/ResourceManager.h"
#include <cstdio>

namespace Ship {
FolderArchive::FolderArchive(const std::string& archivePath) : Archive(archivePath) {
    mArchiveBasePath = archivePath + "/";
}

Ship::FolderArchive::~FolderArchive() {
    SPDLOG_TRACE("destruct folderarchive: {}", GetPath());
}

bool FolderArchive::Open() {

    auto fileEntries = Directory::ListFiles(mArchiveBasePath);

    for (auto i = 0; i < fileEntries.size(); i++) {
        auto filePath = StringHelper::Split(fileEntries[i], mArchiveBasePath)[1];
        IndexFile(filePath);
    }

    return true;
}

bool FolderArchive::Close() {
    return true;
}

#if defined(NSO_RLGL)   /* NSO: archives are read only; the only writer (the scene editor via ResourceManager::WriteResource) is not linked */
bool FolderArchive::WriteFile(const std::string& filename, const std::vector<uint8_t>& data) {
    return false;
}
#else
bool FolderArchive::WriteFile(const std::string& filename, const std::vector<uint8_t>& data) {
    Ship::FileHelper::WriteAllBytes(mArchiveBasePath + filename, data);
    return true;
}
#endif

std::shared_ptr<File> Ship::FolderArchive::LoadFile(const std::string& filePath) {
    return LoadFileRaw(filePath);
}

std::shared_ptr<File> Ship::FolderArchive::LoadFile(uint64_t hash) {
    const std::string& filePath =
        *Context::GetRawInstance()->GetResourceManager()->GetArchiveManager()->HashToString(hash);

    return LoadFileRaw(filePath);
}

#if defined(NSO_RLGL)   /* NSO: folder files are read by the host's raylib (LoadFileData). IsPathFile is a regular file, so a
                         * directory stays missing, and an empty file is still a zero-length buffer (LoadFileData returns null
                         * when size is 0). */
extern "C" unsigned char* LoadFileData(const char* fileName, int* dataSize);
extern "C" void UnloadFileData(unsigned char* data);
extern "C" bool IsPathFile(const char* path);

std::shared_ptr<File> FolderArchive::LoadFileRaw(const std::string& filePath) {
    const std::string path = mArchiveBasePath + filePath;
    if (!IsPathFile(path.c_str())) {   // was FileHelper::Exists: a directory or a missing path is not a regular file
        return nullptr;
    }
    int size = 0;
    unsigned char* data = LoadFileData(path.c_str(), &size);
    auto fileToLoad = std::make_shared<File>();
    if (data == nullptr) {
        /* LoadFileData returns null for both an empty file (size 0, no alloc) and an unreadable
         * regular file (fopen fails). Probe open: an empty file opens, an unreadable one does not,
         * so the latter still comes back as missing, as FileHelper::Exists did. */
        FILE* probe = fopen(path.c_str(), "rb");
        if (probe == nullptr) {
            return nullptr;
        }
        fclose(probe);
        fileToLoad->Buffer = std::make_shared<std::vector<char>>();   // empty regular file
    } else {
        fileToLoad->Buffer = std::make_shared<std::vector<char>>(reinterpret_cast<char*>(data),
                                                                 reinterpret_cast<char*>(data) + size);
        UnloadFileData(data);
    }
    fileToLoad->IsLoaded = true;
    return fileToLoad;
}
#else
std::shared_ptr<File> FolderArchive::LoadFileRaw(const std::string& filePath) {
    if (Ship::FileHelper::Exists(mArchiveBasePath + filePath)) {
        auto data = Ship::FileHelper::ReadAllBytes(mArchiveBasePath + filePath);
        auto fileToLoad = std::make_shared<File>();

        fileToLoad->Buffer = std::make_shared<std::vector<char>>(data.size());
        memcpy(fileToLoad->Buffer->data(), data.data(), data.size());

        fileToLoad->IsLoaded = true;

        return fileToLoad;
    } else {
        return nullptr;
    }
}
#endif

std::shared_ptr<File> FolderArchive::LoadFileRaw(uint64_t hash) {
    const std::string& filePath =
        *Context::GetRawInstance()->GetResourceManager()->GetArchiveManager()->HashToString(hash);

    return LoadFileRaw(filePath);
}
} // namespace Ship
