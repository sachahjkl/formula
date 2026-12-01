// The product of two random 512x512 matrices of f64 in the order i-k-j. The
// elements are integers from 0 to 15, so the checksum is exact.

const SIZE: usize = 512;

/// A linear congruential generator of 64 bits (the constants of Knuth's MMIX),
/// the same in the four languages.
struct Random {
    state: u64,
}

impl Random {
    fn new() -> Self {
        Random { state: 42 }
    }

    fn next(&mut self) -> u32 {
        self.state = self
            .state
            .wrapping_mul(6364136223846793005)
            .wrapping_add(1442695040888963407);
        (self.state >> 32) as u32
    }
}

fn multiply(a: &[f64], b: &[f64], c: &mut [f64]) {
    for (row_a, row_c) in a.chunks_exact(SIZE).zip(c.chunks_exact_mut(SIZE)) {
        for (&a_ik, row_b) in row_a.iter().zip(b.chunks_exact(SIZE)) {
            for (c_ij, &b_kj) in row_c.iter_mut().zip(row_b) {
                *c_ij += a_ik * b_kj;
            }
        }
    }
}

fn main() {
    let mut random = Random::new();
    let a: Vec<f64> = (0..SIZE * SIZE).map(|_| (random.next() >> 28) as f64).collect();
    let b: Vec<f64> = (0..SIZE * SIZE).map(|_| (random.next() >> 28) as f64).collect();
    let mut c = vec![0.0; SIZE * SIZE];
    multiply(&a, &b, &mut c);
    let sum: f64 = c.iter().sum();
    println!("{}", sum as u64);
}
