// src/memory/memory_index.cpp — Spec §4.3 + bonus (spec §9): AVL balancing.
//
// A binary search tree keyed by id (smaller ids left, larger ids right).
// To stop the tree from turning into a linked list when ids arrive as
// 1, 2, 3, ..., every node stores its height, and after every insert and
// remove we rotate so that the two subtrees of any node differ in height
// by at most 1 (that is the AVL rule).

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
// AVL helpers: heights, balance factor, rotations
// ---------------------------------------------------------------------------

// the stored height of a subtree; an empty subtree has height 0
int MemoryIndex::node_height(const Node* n) {
    return (n == nullptr) ? 0 : n->height;
}

// recompute n->height from its children (call after the children changed)
void MemoryIndex::update_height(Node* n) {
    int lh = node_height(n->left);
    int rh = node_height(n->right);
    n->height = 1 + (lh > rh ? lh : rh);
}

// balance factor = height(left) - height(right)
//    > 0  : left side is taller
//    < 0  : right side is taller
// AVL rule: it must always be -1, 0 or +1
int MemoryIndex::balance_factor(const Node* n) {
    return node_height(n->left) - node_height(n->right);
}

/* Right rotation (used when the LEFT side is too tall):

          y                 x
         / \               / \
        x   C     --->    A   y
       / \                   / \
      A   B                 B   C

   B has ids between x and y, so it can move across and still be sorted.
   Returns x, the new root of this subtree, so the caller can relink it. */
MemoryIndex::Node* MemoryIndex::rotate_right(Node* y) {
    Node* x = y->left;
    y->left = x->right;      // B moves over to be y's left child
    x->right = y;            // y becomes x's right child

    update_height(y);        // y is lower now, so fix its height FIRST
    update_height(x);        // then x, which depends on y
    return x;
}

/* Left rotation (used when the RIGHT side is too tall): the mirror image.

        x                      y
       / \                    / \
      A   y        --->      x   C
         / \                / \
        B   C              A   B */
MemoryIndex::Node* MemoryIndex::rotate_left(Node* x) {
    Node* y = x->right;
    x->right = y->left;      // B moves over to be x's right child
    y->left = x;             // x becomes y's left child

    update_height(x);        // x is lower now, fix it FIRST
    update_height(y);
    return y;
}

// Makes sure n obeys the AVL rule, assuming both of its subtrees already do
// (true because we call this on the way back up from an insert/remove).
// Returns the root of the (possibly rotated) subtree.
MemoryIndex::Node* MemoryIndex::rebalance(Node* n) {
    update_height(n);
    int bf = balance_factor(n);

    if (bf > 1) {
        // left side too tall
        if (balance_factor(n->left) < 0) {
            // LEFT-RIGHT case: the extra height is on the left child's RIGHT side.
            // Turn it into a left-left case first.
            n->left = rotate_left(n->left);
        }
        // LEFT-LEFT case (also what remove needs when the left child has bf == 0)
        return rotate_right(n);
    }

    if (bf < -1) {
        // right side too tall
        if (balance_factor(n->right) > 0) {
            // RIGHT-LEFT case: turn it into a right-right case first
            n->right = rotate_right(n->right);
        }
        // RIGHT-RIGHT case
        return rotate_left(n);
    }

    return n;   // already balanced
}

// ---------------------------------------------------------------------------
// insert / find
// ---------------------------------------------------------------------------

// Inserts rec into the subtree rooted at n and returns the new subtree root.
// *inserted tells the caller whether a new node was really added.
// (rec is only moved from if it is actually inserted, so a duplicate is untouched.)
MemoryIndex::Node* MemoryIndex::insert_node(Node* n, MemoryRecord& rec, bool* inserted) {
    if (n == nullptr) {
        Node* fresh = new Node;               // height starts at 1
        fresh->rec = std::move(rec);
        *inserted = true;
        return fresh;
    }

    if (rec.id == n->rec.id) {
        *inserted = false;                    // duplicate id: change nothing
        return n;
    }

    if (rec.id < n->rec.id) n->left = insert_node(n->left, rec, inserted);
    else                    n->right = insert_node(n->right, rec, inserted);

    // on the way back up, fix this node's height and rotate if needed
    return rebalance(n);
}

bool MemoryIndex::insert(MemoryRecord rec) {
    bool inserted = false;
    root_ = insert_node(root_, rec, &inserted);   // root_ can change after a rotation
    if (inserted) ++count_;
    return inserted;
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
            // leaf, or only a right child: the right child (maybe nullptr)
            // takes this node's place. That child's subtree was already
            // balanced, so nothing more to fix at this node.
            Node* child = n->right;
            delete n;
            return child;
        }
        if (n->right == nullptr) {
            // only a left child
            Node* child = n->left;
            delete n;
            return child;
        }

        // two children: the in-order successor is the leftmost node of the
        // right subtree
        Node* succ = n->right;
        while (succ->left != nullptr) succ = succ->left;

        // copy the successor's record into this node...
        n->rec = succ->rec;
        // ...then remove the successor node from the right subtree
        bool dummy = false;
        n->right = remove_node(n->right, n->rec.id, &dummy);
    }

    // a node was removed somewhere below n, so n's subtrees may now differ
    // in height by 2: fix the height and rotate if needed.
    // (removing can unbalance EVERY ancestor, so we do this on the way back
    // up through all of them, not just once)
    return rebalance(n);
}

bool MemoryIndex::remove(std::uint64_t id) {
    bool removed = false;
    root_ = remove_node(root_, id, &removed);         // root_ changes if the root is removed or rotated
    if (removed) --count_;                            // count exactly once, here
    return removed;
}

// ---------------------------------------------------------------------------
// size / height / traversal
// ---------------------------------------------------------------------------

std::size_t MemoryIndex::size() const noexcept { return count_; }

// Walks the whole tree to compute the TRUE height instead of trusting the
// stored Node::height values. That way height() is an independent check of
// the balancing: if a stored height were ever wrong, the real tree would get
// tall and the tests would notice.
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
