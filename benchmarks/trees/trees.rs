// Binary trees built and freed: a stretch tree of depth MAX_DEPTH + 1, a tree
// that lives to the end, then many trees of each depth from MIN_DEPTH to
// MAX_DEPTH by steps of 2, each built, walked and freed. The result is the sum
// of the node counts of all the walks. Each node is one Box: one allocation of
// the global allocator (malloc of the C library) and one free when it drops.

const MIN_DEPTH: u32 = 4;
const MAX_DEPTH: u32 = 16;

struct Node {
    left: Option<Box<Node>>,
    right: Option<Box<Node>>,
}

fn tree_make(depth: u32) -> Box<Node> {
    if depth > 0 {
        Box::new(Node { left: Some(tree_make(depth - 1)), right: Some(tree_make(depth - 1)) })
    } else {
        Box::new(Node { left: None, right: None })
    }
}

fn tree_check(node: &Node) -> u64 {
    match (&node.left, &node.right) {
        (Some(left), Some(right)) => 1 + tree_check(left) + tree_check(right),
        _ => 1,
    }
}

fn main() {
    let mut total = 0;
    total += tree_check(&tree_make(MAX_DEPTH + 1));
    let long_lived = tree_make(MAX_DEPTH);
    for depth in (MIN_DEPTH..=MAX_DEPTH).step_by(2) {
        let iterations = 1 << (MAX_DEPTH - depth + MIN_DEPTH);
        for _ in 0..iterations {
            total += tree_check(&tree_make(depth));
        }
    }
    total += tree_check(&long_lived);
    println!("{}", total);
}
