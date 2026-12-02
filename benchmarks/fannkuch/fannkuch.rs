// Pancake flips over each permutation of N elements: for each one, reverse
// the first p[0] + 1 elements until p[0] is 0, and count the flips. The
// permutations come in the order of the rotations of a counter. The result is
// a checksum (plus the flips of the even permutations, minus those of the odd
// ones) and the greatest count of flips.

const N: usize = 10;

fn main() {
    let mut permutation: [usize; N] = std::array::from_fn(|i| i);
    let mut counter = [0usize; N];
    let mut checksum: i32 = 0;
    let mut max_flips = 0;
    let mut index = 0;
    let mut r = N;
    loop {
        while r != 1 {
            counter[r - 1] = r;
            r -= 1;
        }
        let mut flipped = permutation;
        let mut flips = 0;
        let mut first = flipped[0];
        while first != 0 {
            flipped[..=first].reverse();
            flips += 1;
            first = flipped[0];
        }
        max_flips = max_flips.max(flips);
        checksum += if index % 2 == 0 { flips } else { -flips };
        // The next permutation: rotate the first r + 1 elements left by one,
        // until a counter does not wrap.
        loop {
            if r == N {
                println!("{} {}", checksum, max_flips);
                return;
            }
            permutation[..=r].rotate_left(1);
            counter[r] -= 1;
            if counter[r] > 0 {
                break;
            }
            r += 1;
        }
        index += 1;
    }
}
