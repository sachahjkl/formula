// Counts the ways to put N queens on an N x N board with no two on one row,
// column or diagonal: a depth-first search with one call for each row, and
// the taken columns and diagonals as bit masks.

const N: u32 = 14;

/// columns, left and right hold the columns that a queen above takes, in this
/// row, by its column and by its two diagonals.
fn solve(columns: u32, left: u32, right: u32, all: u32) -> u64 {
    if columns == all {
        return 1;
    }
    let mut count = 0;
    let mut free = all & !(columns | left | right);
    while free != 0 {
        let bit = free & free.wrapping_neg();
        free ^= bit;
        count += solve(columns | bit, (left | bit) << 1, (right | bit) >> 1, all);
    }
    count
}

fn main() {
    println!("{}", solve(0, 0, 0, (1 << N) - 1));
}
