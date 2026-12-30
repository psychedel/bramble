// SPDX-License-Identifier: GPL-3.0-only
#include "HostFileSystem.h"

#include "System/Console/Trace.h"
#include "System/FileSystem/I_File.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <system_error>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

class HostFile : public I_File {
public:
  HostFile(std::FILE *file, bool written) : file_(file), written_(written) {}
  ~HostFile() override { Close(); }

  int Read(void *ptr, int size) override {
    if (!file_ || size < 0) {
      return -1;
    }
    size_t read = std::fread(ptr, 1, static_cast<size_t>(size), file_);
    if (read == 0 && std::ferror(file_)) {
      return -1;
    }
    return static_cast<int>(read);
  }

  int GetC() override {
    if (!file_) {
      return -1;
    }
    return std::fgetc(file_);
  }

  int Write(const void *ptr, int size, int nmemb) override {
    if (!file_) {
      return -1;
    }
    size_t bytes = static_cast<size_t>(size) * static_cast<size_t>(nmemb);
    size_t written = std::fwrite(ptr, 1, bytes, file_);
    if (written != bytes) {
      return -1;
    }
    return static_cast<int>(written);
  }

  void Seek(long offset, int whence) override {
    if (!file_) {
      return;
    }
    // The device's SEEK_END ignores the offset and lands on the file end.
    if (whence == SEEK_END) {
      offset = 0;
    }
    std::fseek(file_, offset, whence);
  }

  long Tell() override { return file_ ? std::ftell(file_) : -1; }
  int Error() override { return file_ ? std::ferror(file_) : 1; }
  // On to the card, not only to the system: the device may lose power at any time.
  bool Sync() override {
    if (!file_ || std::fflush(file_) != 0) {
      return false;
    }
#ifdef _WIN32
    return true;
#else
    return !written_ || fsync(fileno(file_)) == 0;
#endif
  }
  void Dispose() override { delete this; }

protected:
  bool Close() override {
    if (!file_) {
      return true;
    }
    bool ok = Sync();
    ok = std::fclose(file_) == 0 && ok;
    file_ = nullptr;
    return ok;
  }

private:
  std::FILE *file_;
  bool written_;
};

std::string toLower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  return s;
}

std::FILE *openFile(const fs::path &path, const char *mode) {
#ifdef _WIN32
  std::wstring wmode(mode, mode + std::strlen(mode));
  return _wfopen(path.c_str(), wmode.c_str());
#else
  return std::fopen(path.c_str(), mode);
#endif
}

} // namespace

HostFileSystem::HostFileSystem(fs::path root) {
  std::error_code ec;
  root_ = fs::weakly_canonical(root, ec);
  if (ec) {
    root_ = fs::absolute(root);
  }
}

bool HostFileSystem::resolve(const char *path, fs::path &out) const {
  if (path == nullptr) {
    return false;
  }
  fs::path result = root_;
  std::string part;
  auto flush = [&]() -> bool {
    if (part.empty() || part == ".") {
      part.clear();
      return true;
    }
    if (part == "..") {
      return false; // firmware never needs it; refuse to leave the root
    }
    result /= fs::u8path(part);
    part.clear();
    return true;
  };
  for (const char *p = path; *p; ++p) {
    if (*p == '/' || *p == 0x5C) { // forward or back slash
      if (!flush()) {
        return false;
      }
    } else {
      part.push_back(*p);
    }
  }
  if (!flush()) {
    return false;
  }
  out = result;
  return true;
}

FileHandle HostFileSystem::Open(const char *name, const char *mode) {
  if (!mode || !*mode) {
    return FileHandle();
  }
  fs::path path;
  if (!resolve(name, path)) {
    return FileHandle();
  }
  const bool plus = std::strchr(mode, '+') != nullptr;
  const char *hostMode = nullptr;
  switch (*mode) {
  case 'r':
    hostMode = (plus && !readOnly_) ? "r+b" : "rb";
    break;
  case 'w':
    if (readOnly_) {
      return FileHandle();
    }
    hostMode = plus ? "w+b" : "wb";
    break;
  default:
    Trace::Error("Invalid mode: %s", mode);
    return FileHandle();
  }
  std::error_code ec;
  if (fs::is_directory(path, ec)) {
    return FileHandle();
  }
  std::FILE *file = openFile(path, hostMode);
  if (!file) {
    Trace::Error("FILESYSTEM: Cannot open file:%s (mode:%s)", name, mode);
    return FileHandle();
  }
  return MakeFileHandle(new HostFile(file, *mode != 'r' || plus));
}

bool HostFileSystem::ListDirectory(const char *absoluteDir,
                                   etl::ivector<FileSystemEntry> *entries,
                                   const char *filter, bool directoriesOnly,
                                   bool includeHidden) {
  size_t total = 0;
  if (!ListDirectoryPage(absoluteDir, entries, filter, directoriesOnly,
                         includeHidden, 0, total)) {
    return false;
  }
  if (total > entries->size()) {
    SetLastListDirectoryStatus(DirectoryListStatus::Truncated);
    return false;
  }
  return true;
}

// The entries from number `offset` on, as many as fit; totalMatches counts all.
bool HostFileSystem::ListDirectoryPage(const char *absoluteDir,
                                       etl::ivector<FileSystemEntry> *entries,
                                       const char *filter, bool directoriesOnly,
                                       bool includeHidden, size_t offset,
                                       size_t &totalMatches) {
  totalMatches = 0;
  SetLastListDirectoryStatus(DirectoryListStatus::Ok);
  if (entries == nullptr) {
    SetLastListDirectoryStatus(DirectoryListStatus::Error);
    return false;
  }
  entries->clear();

  fs::path dir;
  if (absoluteDir == nullptr || absoluteDir[0] != '/' ||
      !resolve(absoluteDir, dir)) {
    SetLastListDirectoryStatus(DirectoryListStatus::Error);
    return false;
  }

  std::error_code ec;
  fs::directory_iterator it(dir, ec);
  if (ec) {
    SetLastListDirectoryStatus(DirectoryListStatus::Error);
    return false;
  }

  const std::string lowerFilter = toLower(filter ? filter : "");

  // FAT returns entries in on-disk order; a stable order here keeps listings
  // reproducible across runs. The sample pool sorts by name anyway.
  std::vector<fs::directory_entry> sorted;
  for (const auto &entry : it) {
    sorted.push_back(entry);
  }
  std::sort(sorted.begin(), sorted.end(),
            [](const fs::directory_entry &a, const fs::directory_entry &b) {
              return a.path().filename() < b.path().filename();
            });

  for (const auto &entry : sorted) {
    const std::string name = entry.path().filename().string();
    const bool isDir = entry.is_directory(ec);
    const bool isHidden = !name.empty() && name[0] == '.';
    if (!includeHidden && isHidden) {
      continue;
    }
    if (directoriesOnly && !isDir) {
      continue;
    }
    if (name.size() >= PFILENAME_SIZE) {
      SetLastListDirectoryStatus(DirectoryListStatus::Error);
      return false;
    }
    // Same rule as the device: case-insensitive substring, files only.
    if (!isDir && !lowerFilter.empty() &&
        toLower(name).find(lowerFilter) == std::string::npos) {
      continue;
    }
    if (totalMatches++ < offset || entries->full()) {
      continue;
    }
    FileSystemEntry out;
    out.name = name.c_str();
    out.type = isDir ? PFT_DIR : PFT_FILE;
    out.size = isDir ? 0 : entry.file_size(ec);
    out.isHidden = isHidden;
    entries->push_back(out);
  }
  return true;
}

bool HostFileSystem::DeleteFile(const char *name) {
  fs::path path;
  std::error_code ec;
  if (readOnly_ || !resolve(name, path) || !fs::is_regular_file(path, ec)) {
    return false;
  }
  return fs::remove(path, ec);
}

bool HostFileSystem::DeleteDir(const char *name) {
  fs::path path;
  std::error_code ec;
  if (readOnly_ || !resolve(name, path) || !fs::is_directory(path, ec) ||
      path == root_) {
    return false;
  }
  return fs::remove(path, ec); // fails unless empty, like f_unlink
}

bool HostFileSystem::exists(const char *path) {
  fs::path resolved;
  std::error_code ec;
  return resolve(path, resolved) && fs::exists(resolved, ec);
}

bool HostFileSystem::makeDir(const char *path, bool pFlag) {
  fs::path resolved;
  if (readOnly_ || !resolve(path, resolved)) {
    return false;
  }
  std::error_code ec;
  if (pFlag) {
    fs::create_directories(resolved, ec);
    return !ec && fs::is_directory(resolved, ec);
  }
  return fs::create_directory(resolved, ec);
}

bool HostFileSystem::CopyFile(const char *srcFilename,
                              const char *destFilename) {
  fs::path src, dst;
  if (readOnly_ || !resolve(srcFilename, src) ||
      !resolve(destFilename, dst)) {
    return false;
  }
  std::error_code ec;
  return fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
}

bool HostFileSystem::MoveFile(const char *srcFilename,
                              const char *destFilename) {
  fs::path src, dst;
  if (readOnly_ || !resolve(srcFilename, src) ||
      !resolve(destFilename, dst)) {
    return false;
  }
  std::error_code ec;
  if (fs::exists(dst, ec)) {
    return false; // f_rename refuses to overwrite
  }
  fs::rename(src, dst, ec);
  return !ec;
}

bool HostFileSystem::RenameDir(const char *srcPath, const char *destPath) {
  fs::path src;
  std::error_code ec;
  return resolve(srcPath, src) && fs::is_directory(src, ec) &&
         MoveFile(srcPath, destPath);
}

bool HostFileSystem::GetFreeSpaceBytes(const char *path, uint64_t &bytes) {
  bytes = 0;
  fs::path resolved;
  std::error_code ec;
  if (!resolve(path, resolved)) {
    return false;
  }
  const fs::space_info space = fs::space(resolved, ec);
  if (ec) {
    return false;
  }
  bytes = space.available;
  return true;
}
