// Copyright (c) 2023-2027 Renmin University of China
// SPDX-License-Identifier: MulanPSL-2.0

#include "rm_scan.h"

#include "rm_file_handle.h"

/**
 * @brief 初始化file_handle和rid
 * @param file_handle
 */
RmScan::RmScan(const RmFileHandle* file_handle)
    : file_handle_(file_handle), rid_{.page_no = RM_FIRST_RECORD_PAGE, .slot_no = -1} {
    advance_to_next_record();
}

/**
 * @brief 找到文件中下一个存放了记录的位置
 */
void RmScan::next() {
    if (!is_end()) {
        advance_to_next_record();
    }
}

void RmScan::advance_to_next_record() {
    const auto& file_hdr = file_handle_->file_hdr_;
    int previous_slot = rid_.slot_no;
    for (int page_no = rid_.page_no; page_no < file_hdr.num_pages; ++page_no) {
        auto page = file_handle_->fetch_page_guard(page_no);
        if (!page.valid()) {
            throw InternalError("failed to fetch record page during scan");
        }
        const int slot_no = Bitmap::next_bit(true, page->bitmap, file_hdr.num_records_per_page, previous_slot);
        if (slot_no < file_hdr.num_records_per_page) {
            rid_ = {.page_no = page_no, .slot_no = slot_no};
            return;
        }
        previous_slot = -1;
    }
    rid_ = {.page_no = RM_NO_PAGE, .slot_no = -1};
}

/**
 * @brief ​ 判断是否到达文件末尾
 */
bool RmScan::is_end() const { return rid_.page_no == RM_NO_PAGE; }

/**
 * @brief RmScan内部存放的rid
 */
Rid RmScan::rid() const { return rid_; }
