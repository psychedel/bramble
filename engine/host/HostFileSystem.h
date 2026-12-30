// SPDX-License-Identifier: GPL-3.0-only
#ifndef PT_HOST_FILESYSTEM_H
#define PT_HOST_FILESYSTEM_H

#include "System/FileSystem/FileSystem.h"

#include <filesystem>

// Maps the firmware's SD card paths ("/projects/x/ptsav.dat") onto a folder on
// the computer. Point it at a mounted SD card or at a copy of one.
class HostFileSystem : public FileSystem {
public:
  explicit HostFileSystem(std::filesystem::path root);

  FileHandle Open(const char *name, const char *mode) override;
  bool ListDirectory(const char *absoluteDir,
                     etl::ivector<FileSystemEntry> *entries, const char *filter,
                     bool directoriesOnly, bool includeHidden = false) override;
  bool ListDirectoryPage(const char *absoluteDir,
                         etl::ivector<FileSystemEntry> *entries,
                         const char *filter, bool directoriesOnly,
                         bool includeHidden, size_t offset,
                         size_t &totalMatches) override;
  bool RenameDir(const char *srcPath, const char *destPath) override;
  bool GetFreeSpaceBytes(const char *path, uint64_t &bytes) override;
  bool DeleteFile(const char *name) override;
  bool DeleteDir(const char *name) override;
  bool exists(const char *path) override;
  bool makeDir(const char *path, bool pFlag = false) override;
  bool CopyFile(const char *srcFilename, const char *destFilename) override;
  bool MoveFile(const char *srcFilename, const char *destFilename) override;
  bool isExFat() override { return false; }

  const std::filesystem::path &Root() const { return root_; }

  // When set, every operation that would change the folder fails instead.
  void SetReadOnly(bool readOnly) { readOnly_ = readOnly; }

private:
  // Returns false for paths that would escape the root.
  bool resolve(const char *path, std::filesystem::path &out) const;

  std::filesystem::path root_;
  bool readOnly_ = false;
};

#endif
