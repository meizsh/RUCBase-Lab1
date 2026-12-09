// Copyright (c) 2023-2027 Renmin University of China
// SPDX-License-Identifier: MulanPSL-2.0

#include <cstdlib>
#include <filesystem>
#include <unistd.h>

#include "common/errors.h"
#include "gtest/gtest.h"
#include "storage/disk_manager.h"

TEST(DiskFileIdentityTest, AliasesShareOpenState) {
    namespace fs = std::filesystem;
    char directory[] = "/tmp/rucbase-file-identity-XXXXXX";
    ASSERT_NE(mkdtemp(directory), nullptr);
    const fs::path dir(directory);
    const auto path = dir / "identity";
    const auto alias = dir / "." / "identity";
    const auto hard_link = dir / "hardlink";
    DiskManager disk;
    disk.create_file(path.string());
    fs::create_hard_link(path, hard_link);
    const int fd = disk.open_file(path.string());

    for (const auto& name : {alias, hard_link}) {
        SCOPED_TRACE(name.string());
        EXPECT_THROW(disk.close_file(disk.open_file(name.string())), FileNotClosedError);
        EXPECT_THROW(disk.destroy_file(name.string()), FileNotClosedError);
        ASSERT_TRUE(fs::exists(name));
        EXPECT_EQ(disk.get_file_fd(name.string()), fd);
    }

    // The original name can move while the descriptor still identifies the inode.
    const auto moved = dir / "moved";
    fs::rename(path, moved);
    EXPECT_EQ(disk.get_file_fd(moved.string()), fd);
    disk.close_file(fd);
    const int reopened = disk.get_file_fd(hard_link.string());
    EXPECT_EQ(disk.get_file_name(reopened), hard_link.string());
    disk.close_file(reopened);
    disk.destroy_file(hard_link.string());
    disk.destroy_file(moved.string());
    fs::remove(dir);
}

