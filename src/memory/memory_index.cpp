// src/memory/memory_index.cpp — YOU IMPLEMENT. Spec §4.3.

#include "memory/memory_index.h"

#include <algorithm>
#include <utility>

MemoryIndex::~MemoryIndex() {
    clear();
}

bool MemoryIndex::insert(MemoryRecord rec) {
    Node** link = &root_;
    while (*link != nullptr) {
        if (rec.id < (*link)->rec.id) {
            link = &(*link)->left;
        } else if (rec.id > (*link)->rec.id) {
            link = &(*link)->right;
        } else {
            return false;
        }
    }

    *link = new Node{std::move(rec), nullptr, nullptr};
    ++count_;
    return true;
}

const MemoryRecord* MemoryIndex::find(std::uint64_t id) const {
    const Node* node = root_;
    while (node != nullptr) {
        if (id < node->rec.id) {
            node = node->left;
        } else if (id > node->rec.id) {
            node = node->right;
        } else {
            return &node->rec;
        }
    }
    return nullptr;
}

bool MemoryIndex::remove(std::uint64_t id) {
    Node** link = &root_;
    while (*link != nullptr && (*link)->rec.id != id) {
        if (id < (*link)->rec.id) {
            link = &(*link)->left;
        } else {
            link = &(*link)->right;
        }
    }
    if (*link == nullptr) {
        return false;
    }

    Node* node = *link;
    if (node->left != nullptr && node->right != nullptr) {
        Node** successor_link = &node->right;
        while ((*successor_link)->left != nullptr) {
            successor_link = &(*successor_link)->left;
        }

        Node* successor = *successor_link;
        node->rec = successor->rec;
        *successor_link = successor->right;
        delete successor;
    } else {
        *link = node->left != nullptr ? node->left : node->right;
        delete node;
    }

    --count_;
    return true;
}

std::size_t MemoryIndex::size() const noexcept { return count_; }

std::size_t MemoryIndex::height() const {
    return height_of(root_);
}

void MemoryIndex::for_each_in_order(const std::function<void(const MemoryRecord&)>& fn) const {
    in_order(root_, fn);
}

void MemoryIndex::clear() {
    destroy(root_);
    root_ = nullptr;
    count_ = 0;
}

void MemoryIndex::destroy(Node* node) {
    if (node == nullptr) {
        return;
    }
    destroy(node->left);
    destroy(node->right);
    delete node;
}

std::size_t MemoryIndex::height_of(const Node* node) {
    if (node == nullptr) {
        return 0;
    }
    return 1 + std::max(height_of(node->left), height_of(node->right));
}

void MemoryIndex::in_order(const Node* node,
                           const std::function<void(const MemoryRecord&)>& fn) {
    if (node == nullptr) {
        return;
    }
    in_order(node->left, fn);
    fn(node->rec);
    in_order(node->right, fn);
}
