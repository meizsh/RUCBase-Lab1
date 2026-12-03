// Copyright (c) 2023-2027 Renmin University of China
// SPDX-License-Identifier: MulanPSL-2.0

#include "buffer_pool_manager.h"

#include "disk_manager.h"

// 调用者持有 latch_。返回时帧已退出空闲链表或 LRU，可以安全复用。
bool BufferPoolManager::find_victim_page(frame_id_t* frame_id) {
    if (!free_list_.empty()) {
        *frame_id = free_list_.front();
        free_list_.pop_front();
        return true;
    }
    if (!replacer_->victim(frame_id)) {
        return false;
    }

    Page& page = pages_[*frame_id];
    if (page.is_dirty_) {
        try {
            write_back(page);
        } catch (...) {
            // 写回失败时旧页仍在页表里，恢复其可淘汰状态。
            replacer_->unpin(*frame_id);
            throw;
        }
    }
    return true;
}

// 调用者持有 latch_，且旧页已完成必要的写回。无效的新页号表示清空该帧。
void BufferPoolManager::update_page(Page* page, PageId new_page_id, frame_id_t frame_id) {
    page_table_.erase(page->id_);
    page->id_ = new_page_id;
    page->reset_memory();
    page->is_dirty_ = false;
    page->pin_count_ = 0;
    if (new_page_id.page_no != INVALID_PAGE_ID) {
        page_table_.emplace(new_page_id, frame_id);
    }
}

Page* BufferPoolManager::fetch_page(PageId page_id) {
    std::scoped_lock lock{latch_};
    auto it = page_table_.find(page_id);
    if (it != page_table_.end()) {
        Page& page = pages_[it->second];
        if (page.pin_count_ == 0) {
            replacer_->pin(it->second);
        }
        ++page.pin_count_;
        return &page;
    }

    frame_id_t frame_id;
    if (!find_victim_page(&frame_id)) {
        return nullptr;
    }
    Page& page = pages_[frame_id];
    update_page(&page, page_id, frame_id);
    try {
        disk_manager_->read_page(page_id.fd, page_id.page_no, page.get_data(), PAGE_SIZE);
    } catch (...) {
        // 读取不完整的页不能被后续 fetch 命中，回收帧后让调用者处理 I/O 错误。
        update_page(&page, PageId{}, frame_id);
        free_list_.push_front(frame_id);
        throw;
    }
    page.pin_count_ = 1;
    return &page;
}

bool BufferPoolManager::unpin_page(PageId page_id, bool is_dirty) {
    std::scoped_lock lock{latch_};
    auto it = page_table_.find(page_id);
    if (it == page_table_.end()) {
        return false;
    }
    Page& page = pages_[it->second];
    if (page.pin_count_ == 0) {
        return false;
    }
    page.is_dirty_ = page.is_dirty_ || is_dirty;
    if (--page.pin_count_ == 0) {
        replacer_->unpin(it->second);
    }
    return true;
}

void BufferPoolManager::write_back(Page& page) {
    disk_manager_->write_page(page.id_.fd, page.id_.page_no, page.get_data(), PAGE_SIZE);
    page.is_dirty_ = false;
}

bool BufferPoolManager::flush_page(PageId page_id) {
    std::scoped_lock lock{latch_};
    auto it = page_table_.find(page_id);
    if (it == page_table_.end()) {
        return false;
    }
    write_back(pages_[it->second]);
    return true;
}

Page* BufferPoolManager::new_page(PageId* page_id) {
    std::scoped_lock lock{latch_};
    frame_id_t frame_id;
    if (!find_victim_page(&frame_id)) {
        return nullptr;
    }
    Page& page = pages_[frame_id];
    page_id->page_no = disk_manager_->allocate_page(page_id->fd);
    update_page(&page, *page_id, frame_id);
    page.pin_count_ = 1;
    // allocate_page 只分配页号；新页的零填充内容在第一次写回前仅存在于内存。
    page.is_dirty_ = true;
    return &page;
}

bool BufferPoolManager::delete_page(PageId page_id) {
    std::scoped_lock lock{latch_};
    auto it = page_table_.find(page_id);
    if (it == page_table_.end()) {
        return true;
    }
    const frame_id_t frame_id = it->second;
    Page& page = pages_[frame_id];
    if (page.pin_count_ != 0) {
        return false;
    }
    if (page.is_dirty_) {
        write_back(page);
    }
    replacer_->pin(frame_id);
    update_page(&page, PageId{}, frame_id);
    free_list_.push_back(frame_id);
    return true;
}

void BufferPoolManager::flush_all_pages(int fd) {
    std::scoped_lock lock{latch_};
    for (const auto& [page_id, frame_id] : page_table_) {
        if (page_id.fd == fd) {
            write_back(pages_[frame_id]);
        }
    }
}
