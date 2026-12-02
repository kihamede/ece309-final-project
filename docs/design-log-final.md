# Final Project Design Log
**Author:** Khalid Hamedelneel  
**Previous projects:** This project uses my existing Project 2 and Project 3 implementations rather than the instructor's reference versions.  
**Development tools and AI assistance:** I used CMake and GCC to configure and compile the project, CTest to run automated tests, and AddressSanitizer and UndefinedBehaviorSanitizer to check for memory errors and undefined behavior. I used ChatGPT for general explanations of the Final Project specifications, assistance integrating my previous Project 2 and Project 3 code, and multiple rounds of code verification and documentation review. ChatGPT did not generate any of the new code for this Final Project. However, some code carried forward from Project 3 was generated with ChatGPT. I previously disclosed that assistance and received a point deduction for it in Project 3.

## 1. LRU cache: why get and put are O(1)
The cache combines an `unordered_map<Key, Node*>` with my doubly linked list (`head_` = most recent; `tail_` = least recent).

**(a) `get` hit on a middle node `n`:** `unlink(n)` updates `n->prev->next` and `n->next->prev` to bypass `n`, then clears `n->prev` and `n->next`. `push_front(n)` sets `n->prev = nullptr`, `n->next = head_`, `head_->prev = n`, and `head_ = n`. The tail does not change.

**(b) `put` with eviction:** `victim = tail_`. Unlinking it moves `tail_` to the previous node and sets the new `tail_->next = nullptr`; the removed node's pointers are cleared. Then `map_.erase(victim->key)`, `delete victim`, add the new node at the front, and insert its map entry.

The map finds nodes in expected O(1), and each operation makes a fixed number of pointer changes, even when the cache is large. Neither operation walks the list.

## 2. Heap and top_k
`top_k` keeps a min-heap of at most k items. Each of the n items costs one comparison with the top, and at most one pop and one push, each O(log k). That is O(n log k), against O(n log n) for sorting everything. The extra space is O(k). Measured on 100,000 random ints (ASan build): **top_k(k=10) = 15.279 ms, std::sort = 108.949 ms**, about 7x faster. The gap grows as k stays small and n grows.

## 3. BST height
`bst_height_sequential_vs_shuffled` measured IDs 1–1000: **in-order insertion height = 1000; shuffled insertion height = 25**. The increasing keys form a chain of right children, making worst-case `find` O(n) instead of O(log n). My final reflection discusses why an AVL tree would help.

## 4. Three colors in DFS
Gray means a node is on the current recursion path; black means it is finished. An edge to gray is a cycle, but an edge to black is not. A two-color visited/not-visited algorithm can mistake a **diamond** for a cycle: `a>b`, `a>c`, `b>d`, `c>d`. DFS finishes `d` through `b`, and then `c` sees `d` again. Three colors correctly skip that black node and produce `d, b, c, a`. The test `graph_diamond_not_a_cycle_and_path_is_popped` also checks that a finished node leaves the DFS path. For `a>b`, `a>c`, `c>a`, the message must say `cycle: a -> c -> a`, not include `b`.

## 5. Inverted index vs. linear scan
Measured with `index_timing_table` (50 three-word queries per size, ASan build):

| documents | index (ms/query) | linear (ms/query) |
|---|---|---|
| 100 | 0.0264 | 2.5426 |
| 1,000 | 0.0630 | 26.4743 |
| 5,000 | 0.1403 | 128.9566 |

The linear scan re-tokenizes every document on every query, so its time grows in direct proportion to the number of documents (about 10x for 10x more documents). The index only reads the posting lists of the query words, so it depends on how many documents contain those words, not on the total. At 5,000 documents the index is about 919x faster.

## 6. Threat model
The default policy chain blocks common shell metacharacters and forbidden patterns, allows only listed programs, requires confirmation for `git`, `make`, `g++`, and `python3`, and rate-limits requests. In this project commands are simulated, so nothing actually executes. If real execution were added, an allowed program such as `python3` could still be dangerous after confirmation, and substring checks would not catch every possible command. Rate limiting would slow repeated requests but would not provide a complete sandbox.

## 7. What I would design differently
I would make `MemoryIndex` a self-balancing AVL tree instead of a plain BST. My benchmark showed the problem directly: inserting IDs 1–1000 in order gave a height of 1000, while a shuffled order gave 25. `remember` hands out IDs 1, 2, 3, …, so the real workload is the bad case. Every new ID goes to the right of the last one, and the tree becomes a linked list. A `find`, `insert`, or `forget` then walks up to n nodes, so each one is O(n) instead of O(log n). For 1,000 memories that is about 1,000 comparisons per lookup instead of about 10. The deep tree also makes my recursive `remove` and `height` go n calls deep.

An AVL tree stores a height in each node and rotates whenever the two subtrees of a node differ in height by more than 1. That keeps the height at no more than about 1.44·log₂(n), which is about 14 for 1,000 IDs, regardless of insertion order. The cost is more code and more risk. There are four rotation cases (left, right, left-right, right-left). Every node needs an extra height field that must be updated on the way back up. `remove` is the hardest part because deleting a node can unbalance several ancestors and may require rotations all the way up to the root. For a few hundred memories, the plain BST is simple and fast enough, since `recall` walks the tree in order either way, but AVL is the right choice if the store has to scale.
