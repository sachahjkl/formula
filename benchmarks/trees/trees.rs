// Binary trees built and freed: a stretch tree of depth MAX_DEPTH + 1, a tree
// that lives to the end, then many trees of each depth from MIN_DEPTH to
// MAX_DEPTH by steps of 2, each built, walked and freed. The result is the sum
// of the node counts of all the walks. The nodes of a tree come from an arena,
// and a reset of the arena frees the tree, matching the C, Odin and formula versions.

const MIN_DEPTH: u32 = 4;
const MAX_DEPTH: u32 = 16;
const NONE: usize = usize::MAX;

struct Node {
    left: usize,
    right: usize,
}

struct Arena {
    nodes: Vec<Node>,
}

impl Arena {
    fn with_capacity(capacity: usize) -> Self {
        Arena { nodes: Vec::with_capacity(capacity) }
    }

    fn reset(&mut self) {
        self.nodes.clear();
    }
}

fn tree_make(arena: &mut Arena, depth: u32) -> usize {
    let index = arena.nodes.len();
    arena.nodes.push(Node { left: NONE, right: NONE });
    if depth > 0 {
        let left = tree_make(arena, depth - 1);
        let right = tree_make(arena, depth - 1);
        arena.nodes[index].left = left;
        arena.nodes[index].right = right;
    }
    index
}

fn tree_check(arena: &Arena, index: usize) -> u64 {
    let node = &arena.nodes[index];
    if node.left != NONE {
        1 + tree_check(arena, node.left) + tree_check(arena, node.right)
    } else {
        1
    }
}

fn main() {
    let mut work = Arena::with_capacity(2 << (MAX_DEPTH + 1));
    let mut lasting = Arena::with_capacity(2 << MAX_DEPTH);
    let mut total = 0;
    let stretch = tree_make(&mut work, MAX_DEPTH + 1);
    total += tree_check(&work, stretch);
    work.reset();
    let long_lived = tree_make(&mut lasting, MAX_DEPTH);
    for depth in (MIN_DEPTH..=MAX_DEPTH).step_by(2) {
        let iterations = 1 << (MAX_DEPTH - depth + MIN_DEPTH);
        for _ in 0..iterations {
            let tree = tree_make(&mut work, depth);
            total += tree_check(&work, tree);
            work.reset();
        }
    }
    total += tree_check(&lasting, long_lived);
    println!("{}", total);
}
