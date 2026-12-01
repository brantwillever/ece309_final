# Final Project Design Log
**Author:** Brant Willever · **P2 code used:** My own · **P3 code used:** My own
**Tools used:** I used ChatGPT for help with interpreting the spec, as well as to help explain some of the more complicated code concepts, such as comparators. After writing my code, I also verified it with ChatGPT to make sure that it was written properly and that there were no severe bugs present.

## 1. LRU cache: why get and put are O(1)

The LRU cache uses an unordered map for each key to its node, and a doubly linked list ordered from most to least recently used. When 'getting' a middle node, the map locates the node and it is unlinked from the list, before it is then moved to the front of the list as the most recently used node. The previous node's next pointer skips over the node, the next node's prev pointer points to the previous node, and then the moved node's prev becomes null and its next becomes the old head node. The old head's prev then points to the moved node, and head_ becomes the moved node. This operation is expected O(1) because it is the simple rearrangement of a constant number of pointers.

When 'putting' a new key into a full cache, the least recently used node (the tail) is removed and deleted from the list, and the new node is then added to the front of the list as the new head. The tail's previous node's next pointer becomes null and this previous node becomes the new tail_, with the old tail node having its map entry erased before being deleted. The new node's next points to the current head, its prev is set to null, and the head's prev is updated to the new node. Head_ is then updated to the new node. This is also true even if the cache only has a single node, since an insertion simply causes both the head and tail to point to the new node, after the removal of the tail sets head_ and tail_ to null. Similarly to 'put', this operation is expected O(1) because it rearranges a constant number of pointers and performs an expected O(1) hash lookup.

## 2. Heap and top_k

'top_k' stores the k largest items seen at a given point in a min-heap. Inputs are either inserted, replaced, or skipped depending on their value. Since heap operations are O(log k), and there are n inputs, the complexity of 'top_k' is O(n log k). The heap's height is O(log k), and each input takes at most O(log k) to deal with. The extra space bound is O(k). 'top_k' is not O(n log n) because 'top_k' only keeps k items in its heap and at most k items in the result vector. In a test run with 100,000 random items and k = 10, 'top_k' took 2.51288 ms, while 'std::sort' took 24.1221 ms.

## 3. BST height

The measured height was 1,000 for ids 1 through 1,000 inserted in order and 28 for the same ids inserted in a shuffled order. Inserting sequential ids degenerates the tree because each new node is inserted as the right child of the previous node, creating a chain of length n. Therefore, a find() operation closer to the end will be O(n) rather than O(log n). Shuffled insertion is likely to produce a more balanced tree, since children are likely to be inserted on both sides rather than just one. An AVL tree could also be used to guarantee a logarithmic height.

## 4. Three colors in DFS

Gray and black must be different because a gray node means it is still being explored, while a black node is finished being analyzed. An edge to a gray node would prove a cycle, whereas an edge to a black node could point to a shared dependency that DFS has already finished. If 'a' required 'b' and 'c', and 'b' and 'c' required 'd', DFS would finish 'd' while visiting 'b', but when 'd' is reached again from 'c', a visited/non-visited approach could mistake this for a cycle.

## 5. Inverted index vs. linear scan

Average times for 20 queries:
| documents | index (ms/query) | linear (ms/query) |
| --------- | ---------------- | ----------------- |
| 100       | 0.141171         | 0.806485          |
| 1,000     | 0.96401          | 7.15956           |
| 5,000     | 3.48976          | 34.2709           |

The table shows that in these measurements, while both the index and linear search take longer with more documents, the index's query time grows at a smaller rate than linear search's. The index avoids repeated processing of unrelated documents, while linear search processes every document for every query.

## 6. Threat model

The default policy chain defends against suspicious command-line strings and non-allowlisted programs, limits the amount of requests in a given time window, and asks for confirmation to run programs. However, since this project uses simulated commands, it can only protect against so many perceived threats. For example, because 'python3' is allowed, actions that the pattern checker does not recognize could be performed through commands that the string checks do not detect. This policy chain protects against obvious risks, but allowed commands may still carry harmful consequences.

## 7. What I would design differently

If I were to redo this project and design something differently, I would take the time to add more testing across platforms and record some measurements on a second Linux machine with different hardware than my own, since timing will vary based on different hardware and software conditions. I also probably should have tested each new structure through its caller sooner; I had to do a lot of extra troubleshooting since I often waited until I had implemented several different components. This would have allowed me to catch and isolate issues sooner and more easily.