// Binary trees built and freed: a stretch tree of depth MAX_DEPTH + 1, a tree
// that lives to the end, then many trees of each depth from MIN_DEPTH to
// MAX_DEPTH by steps of 2, each built, walked and freed. The result is the sum
// of the node counts of all the walks. The nodes of a tree come from a growing
// virtual memory arena of core:mem/virtual, and free_all of the arena frees
// the tree.
package trees

import "core:fmt"
import "core:mem"
import vmem "core:mem/virtual"

MIN_DEPTH :: 4
MAX_DEPTH :: 16

Node :: struct {
	left, right: ^Node,
}

tree_make :: proc(depth: int, allocator: mem.Allocator) -> ^Node {
	node := new(Node, allocator)
	if depth > 0 {
		node.left = tree_make(depth - 1, allocator)
		node.right = tree_make(depth - 1, allocator)
	}
	return node
}

tree_check :: proc(node: ^Node) -> u64 {
	count: u64 = 1
	if node.left != nil do count += tree_check(node.left) + tree_check(node.right)
	return count
}

main :: proc() {
	work: vmem.Arena
	lasting: vmem.Arena
	if vmem.arena_init_growing(&work) != nil || vmem.arena_init_growing(&lasting) != nil do return
	defer vmem.arena_destroy(&work)
	defer vmem.arena_destroy(&lasting)
	work_allocator := vmem.arena_allocator(&work)
	total: u64
	total += tree_check(tree_make(MAX_DEPTH + 1, work_allocator))
	vmem.arena_free_all(&work)
	long_lived := tree_make(MAX_DEPTH, vmem.arena_allocator(&lasting))
	for depth := MIN_DEPTH; depth <= MAX_DEPTH; depth += 2 {
		iterations := 1 << uint(MAX_DEPTH - depth + MIN_DEPTH)
		for _ in 0..<iterations {
			total += tree_check(tree_make(depth, work_allocator))
			vmem.arena_free_all(&work)
		}
	}
	total += tree_check(long_lived)
	fmt.println(total)
}
