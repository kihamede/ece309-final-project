# Final Project Design Log
**Author:** Khalid Hamedelneel  
**Previous projects:** This project uses my existing Project 2 and Project 3 implementations rather than the instructor's reference versions.  
**Development tools and AI assistance:** I used CMake and GCC for builds, CTest for automated tests, and AddressSanitizer and UndefinedBehaviorSanitizer for memory and undefined-behavior checks.

I used ChatGPT to explain the specifications, integrate previous projects, verify code and benchmarks, review documentation, and clean up test names and comments. ChatGPT did not generate the new graded data structures for this Final Project. However, some code carried forward from Project 3 was generated with ChatGPT. I previously disclosed that assistance and received a point deduction for it in Project 3.

## 1. LRU cache: why get and put are O(1)
The cache is an `unordered_map<Key, Node*>` plus a hand-written doubly linked list (`head_` = newest, `tail_` = oldest).

**(a) `get` hit on a middle node `n`.** `unlink(n)`: `n->prev->next = n->next`, `n->next->prev = n->prev`, then clear `n`'s own pointers. `push_front(n)`: `n->prev = nullptr`, `n->next = head_`, `head_->prev = n`, `head_ = n`. `tail_` is untouched.

**(b) `put` that evicts.** `victim = tail_`; `unlink(victim)` clears the previous node's `next` (or `head_` if alone), sets `tail_ = victim->prev`, and clears the victim's pointers. Erase its map entry, delete it, and count the eviction. `push_front(newnode)` clears `prev`, links `next` to the old head, updates the old head's `prev`, sets `head_`, and sets `tail_` if empty. Then add the map entry.

Each uses a constant number of hash operations and pointer writes, with no list traversal. Thus the expected amortized cost is O(1).

## 2. Heap and top_k
`top_k` keeps a min-heap of at most k items. Each of the n items costs one comparison with the top, plus at most one pop and one push (O(log k) each): O(n log k) time, O(k) space. Review run on 100,000 random ints (ASan build, seed 2026): **top_k(k=10) = 13.001 ms, std::sort = 115.335 ms**, about 8.9x faster.

## 3. BST height: before and after AVL balancing
`remember` hands out ids 1, 2, 3, …, so every new id goes to the right of the last one and a plain BST becomes a linked list: `find`, `insert`, and `forget` walk up to n nodes. My first version printed height **1000** for ids 1..1000 inserted in order (25 when shuffled). I then made `MemoryIndex` an AVL tree: each node stores its height, and after every insert and remove (on the way back up through all ancestors) we rotate whenever the two subtrees differ in height by more than 1. Height is logarithmic (roughly 1.44·log2(n+2)).

Independent review benchmark at n = 10,000, using GCC 14.2, C++17, `-O2`, no sanitizers, and `steady_clock`. Insert IDs 1–10,000 in order or shuffle with seed 99; time 10,000 uniform random successful lookups (seed 2026) separately. Both versions used identical inputs.

| | height | insert (ms) | finds (ms) |
|---|---|---|---|
| plain BST, sequential | 10,000 | 172.109 | 149.533 |
| **AVL, sequential** | **14** | **1.422** | **0.442** |
| plain BST, shuffled | 29 | 0.993 | 0.742 |
| AVL, shuffled | 16 | 2.246 | 0.533 |

My tests print heights 10 and 12 for 1,000 sequential and shuffled AVL inserts. They check 10,000 sequential inserts (height 14, bound 19) and 8,000 random removals (height 13, bound 15, remaining IDs checked against a sorted vector). A separate 30,000-operation test compares against `std::map`. **Tradeoff:** shuffled inserts were about 2.3x slower with balancing, but sequential inserts and lookups were about 121x and 338x faster, respectively, in the review run.

## 4. Three colors in DFS
Gray means "on the current path", black means "finished". Only an edge to a **gray** node is a cycle. In the diamond `a>b, a>c, b>d, c>d`, a two-state visited flag would see `c -> d` reach an already-visited `d` and wrongly report a cycle. With three colors `d` is black, so it is skipped and the order is `d, b, c, a`. I also pop the path when a node turns black: for `a>b, a>c, c>a` the answer is `cycle: a -> c -> a`, with no `b`.

## 5. Inverted index vs. linear scan
Review run: 50 three-word queries per size (ASan build, seed 8):

| documents | index (ms/query) | linear (ms/query) |
|---|---|---|
| 100 | 0.0250 | 2.9700 |
| 1,000 | 0.0631 | 30.0948 |
| 5,000 | 0.1855 | 143.6335 |

Linear search re-tokenizes every document; the index reads only the query words' posting lists. At 5,000 documents it is about 774x faster.

## 6. Threat model
The chain blocks common shell metacharacters and forbidden patterns, allows only listed programs, requires confirmation for certain programs, and limits requests within a time window. However, an allowed program such as `python3` could still perform harmful operations if real command execution were supported, because substring checks cannot detect every unsafe operation. Rate limiting reduces request frequency but does not provide a complete sandbox. In this project, commands are simulated, so nothing actually executes.

## 7. What I would do differently
The AVL work taught me most. Inserting is easy; **remove** is where it gets tricky, because one deletion can unbalance every ancestor, so rebalancing must happen on the way back up through all of them, not once. To check my tests were real, I broke the tree three ways (never rotate, skip the double rotation, forget a height update) and each break made tests fail. I also made `height()` recompute the true height rather than read the stored one, so it is an independent check of the balancing.

Still weak: `order_from` recurses, so a very long dependency chain could overflow the stack (an explicit stack fixes it), and `MemoryStore::recall` still scans every memory, where an inverted index like `SkillIndex` would only touch matching ones.
