// Copyright (c) 2023-2027 Renmin University of China
// SPDX-License-Identifier: MulanPSL-2.0

#pragma once

#include "common/config.h"
#include "common/defs.h"

class RmFileHandle;

class RmScan : public RecScan {
    const RmFileHandle* file_handle_;
    Rid rid_{.page_no = INVALID_PAGE_ID, .slot_no = -1};

    /// @brief 从当前槽位之后寻找下一条记录，找不到则标记扫描结束。
    void advance_to_next_record();

public:
    explicit RmScan(const RmFileHandle* file_handle);

    void next() override;

    bool is_end() const override;

    Rid rid() const override;
};
