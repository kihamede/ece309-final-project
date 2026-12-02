// include/util/min_heap.h
//
// YOU IMPLEMENT (this whole file; it is a template, so the code lives in the
// header). Spec §4.1.
//
// A binary MIN-heap stored in an array (a std::vector), plus top_k(), which
// uses a size-k min-heap to pick the k largest items in O(n log k).
//
// Rules for this file:
//   * Write sift-up and sift-down yourself.
//   * Do NOT use std::priority_queue, std::make_heap / push_heap / pop_heap /
//     sort_heap, std::sort / stable_sort / partial_sort / nth_element, or
//     std::set / multiset / map / multimap (full list: spec §7.3).
//   * std::vector is fine as the storage array; std::swap, std::reverse and
//     std::pair are fine too.
//
// `Less` is a "less-than" function object, exactly like the one std::sort
// takes: less(a, b) is true when a should come before b. The heap keeps the
// SMALLEST element (by less) at the top.

#pragma once
#include <algorithm>
#include <cstddef>
#include <functional>
#include <stdexcept>
#include <utility>
#include <vector>

template <typename T, typename Less = std::less<T>>
class MinHeap {
public:
    explicit MinHeap(Less less = Less()) : less_(std::move(less)) {}

    // Adds value. O(log n).
    void push(T value) {
        // 1. put the new value in the first free slot (the end of the array)
        data_.push_back(std::move(value));
        // 2. it might be smaller than its parent, so move it up until the
        //    heap rule is true again
        sift_up(data_.size() - 1);
    }

    // The smallest element. Throws std::out_of_range if empty. O(1).
    const T& top() const {
        if (data_.empty()) throw std::out_of_range("MinHeap::top on an empty heap");
        return data_[0];   // the smallest element is always the root
    }

    // Removes and returns the smallest element. Throws std::out_of_range if
    // empty. O(log n).
    T pop() {
        if (data_.empty()) throw std::out_of_range("MinHeap::pop on an empty heap");

        T result = std::move(data_[0]);   // save the root so we can return it

        if (data_.size() == 1) {
            // only one element: there is no "last element" to move up
            data_.pop_back();
        } else {
            // move the last element into the hole at the root, shrink the
            // array, and then push the new root down to where it belongs
            data_[0] = std::move(data_.back());
            data_.pop_back();
            sift_down(0);
        }
        return result;
    }

    std::size_t size() const noexcept { return data_.size(); }
    bool        empty() const noexcept { return data_.empty(); }
    void        clear() noexcept { data_.clear(); }

private:
    // ===== YOUR HELPERS AND MEMBERS =====
    // Children of index i are 2i+1 and 2i+2; its parent is (i-1)/2.
    // Suggested: void sift_up(std::size_t i);  void sift_down(std::size_t i);
    // Clue: use std::size_t (not int) for indices, or -Wsign-compare warns
    // every time you compare with data_.size(). Careful: (i-1)/2 with i == 0
    // underflows, so sift_up must stop at i == 0.
    // Clue: in sift_down, the right child may not exist: check
    // 2*i+2 < data_.size() before reading it. Swap with the SMALLER child.

    // Moves the element at index i up while it is smaller than its parent.
    void sift_up(std::size_t i) {
        while (i > 0) {                          // index 0 has no parent
            std::size_t parent = (i - 1) / 2;
            if (less_(data_[i], data_[parent])) {
                std::swap(data_[i], data_[parent]);
                i = parent;                      // keep going from the parent's slot
            } else {
                break;                           // heap rule holds, done
            }
        }
    }

    // Moves the element at index i down while a child is smaller than it.
    void sift_down(std::size_t i) {
        std::size_t n = data_.size();
        while (true) {
            std::size_t left = 2 * i + 1;
            std::size_t right = 2 * i + 2;
            std::size_t smallest = i;            // assume i is already the smallest

            // the children might not exist, so check the index first
            if (left < n && less_(data_[left], data_[smallest])) smallest = left;
            if (right < n && less_(data_[right], data_[smallest])) smallest = right;

            if (smallest == i) break;            // both children are bigger: done
            std::swap(data_[i], data_[smallest]);
            i = smallest;
        }
    }

    std::vector<T> data_;
    Less           less_;
};

// Returns the k LARGEST items of `items` (by `less`), largest first.
//   * k == 0 or items empty -> empty result
//   * k >= items.size()     -> every item, largest first
// Must keep a MinHeap of at most k items (the k largest seen so far, with
// the smallest of them on top), so it runs in O(n log k) time and O(k) extra
// space. Items that compare equal may come out in any order.
template <typename T, typename Less = std::less<T>>
std::vector<T> top_k(const std::vector<T>& items, std::size_t k, Less less = Less()) {
    std::vector<T> result;
    if (k == 0 || items.empty()) return result;   // must come before touching top()

    // The heap holds the k largest items seen so far. Because it is a
    // MIN-heap, the smallest of those k sits on top: that is the one we
    // kick out when something bigger shows up.
    MinHeap<T, Less> heap(less);

    for (const T& item : items) {
        if (heap.size() < k) {
            heap.push(item);                    // still room: just add it
        } else if (less(heap.top(), item)) {
            heap.pop();                         // top is worse than the new item
            heap.push(item);
        }
        // otherwise the item is not good enough, skip it
    }

    // popping gives smallest first, but we want largest first
    while (!heap.empty()) result.push_back(heap.pop());
    std::reverse(result.begin(), result.end());
    return result;
}
