// src/memory/memory_index.cpp — Spec §4.3.
//
// A plain (unbalanced) binary search tree keyed by id.
// Smaller ids go to the left, larger ids go to the right.

#include "memory/memory_index.h"

#include <utility>

// ---------------------------------------------------------------------------
// freeing the tree
// ---------------------------------------------------------------------------

// post-order: free both children first, then the node itself
void MemoryIndex::destroy(Node* n) {
    if (n == nullptr) return;
    destroy(n->left);
    destroy(n->right);
    delete n;
}

MemoryIndex::~MemoryIndex() {
    destroy(root_);
}

void MemoryIndex::clear() {
    destroy(root_);
    root_ = nullptr;    // otherwise the destructor would free everything twice
    count_ = 0;
}

// ---------------------------------------------------------------------------
// insert / find
// ---------------------------------------------------------------------------

bool MemoryIndex::insert(MemoryRecord rec) {
    // walk down the tree, remembering the parent of the spot we fall off at
    Node* parent = nullptr;
    Node* cur = root_;
    while (cur != nullptr) {
        parent = cur;
        if (rec.id == cur->rec.id) return false;     // duplicate id: change nothing
        if (rec.id < cur->rec.id) cur = cur->left;
        else                      cur = cur->right;
    }

    Node* n = new Node;
    n->rec = std::move(rec);

    if (parent == nullptr) {
        root_ = n;                                    // the tree was empty
    } else if (n->rec.id < parent->rec.id) {
        parent->left = n;
    } else {
        parent->right = n;
    }
    ++count_;
    return true;
}

const MemoryRecord* MemoryIndex::find(std::uint64_t id) const {
    const Node* cur = root_;
    while (cur != nullptr) {
        if (id == cur->rec.id) return &cur->rec;
        if (id < cur->rec.id) cur = cur->left;
        else                  cur = cur->right;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// remove
// ---------------------------------------------------------------------------

// Removes id from the subtree starting at n and returns the new root of that
// subtree (so the caller can write  parent->left = remove_node(parent->left, ...)).
MemoryIndex::Node* MemoryIndex::remove_node(Node* n, std::uint64_t id, bool* removed) {
    if (n == nullptr) return nullptr;                 // id is not in this subtree

    if (id < n->rec.id) {
        n->left = remove_node(n->left, id, removed);
    } else if (id > n->rec.id) {
        n->right = remove_node(n->right, id, removed);
    } else {
        // found the node to remove
        *removed = true;

        if (n->left == nullptr) {
            // case 1 (leaf) and case 2 (only a right child):
            // the right child (maybe nullptr) takes this node's place
            Node* child = n->right;
            delete n;
            return child;
        }
        if (n->right == nullptr) {
            // case 2: only a left child
            Node* child = n->left;
            delete n;
            return child;
        }

        // case 3: two children.
        // The in-order successor is the leftmost node of the right subtree.
        Node* succ = n->right;
        while (succ->left != nullptr) succ = succ->left;

        // copy the successor's record into this node...
        n->rec = succ->rec;
        // ...then remove the successor node from the right subtree.
        // (the successor has no left child, so this is a case 1 or 2 removal)
        bool dummy = false;
        n->right = remove_node(n->right, n->rec.id, &dummy);
    }
    return n;
}

bool MemoryIndex::remove(std::uint64_t id) {
    bool removed = false;
    root_ = remove_node(root_, id, &removed);         // root_ changes if the root is removed
    if (removed) --count_;                            // count exactly once, here
    return removed;
}

// ---------------------------------------------------------------------------
// size / height / traversal
// ---------------------------------------------------------------------------

std::size_t MemoryIndex::size() const noexcept { return count_; }

std::size_t MemoryIndex::height_of(const Node* n) {
    if (n == nullptr) return 0;
    std::size_t lh = height_of(n->left);
    std::size_t rh = height_of(n->right);
    return 1 + (lh > rh ? lh : rh);
}

std::size_t MemoryIndex::height() const {
    return height_of(root_);
}

void MemoryIndex::in_order(const Node* n, const std::function<void(const MemoryRecord&)>& fn) {
    if (n == nullptr) return;
    in_order(n->left, fn);      // everything smaller
    fn(n->rec);                 // this node
    in_order(n->right, fn);     // everything bigger
}

void MemoryIndex::for_each_in_order(const std::function<void(const MemoryRecord&)>& fn) const {
    in_order(root_, fn);
}
