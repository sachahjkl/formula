// Sorts 5,000,000 random u32 with a quicksort (median of three, insertion
// sort below 16 elements), then prints a checksum of the sorted array.

const COUNT: usize = 5_000_000;
const SMALL: usize = 16;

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

fn insertion_sort(a: &mut [u32]) {
    for i in 1..a.len() {
        let value = a[i];
        let mut j = i;
        while j > 0 && a[j - 1] > value {
            a[j] = a[j - 1];
            j -= 1;
        }
        a[j] = value;
    }
}

/// Recursion into the smaller part, a loop on the larger one.
fn quick_sort(mut a: &mut [u32]) {
    while a.len() > SMALL + 1 {
        let high = a.len() - 1;
        let middle = high / 2;
        if a[middle] < a[0] {
            a.swap(middle, 0);
        }
        if a[high] < a[0] {
            a.swap(high, 0);
        }
        if a[high] < a[middle] {
            a.swap(high, middle);
        }
        let pivot = a[middle];
        let mut i = 0isize;
        let mut j = high as isize;
        while i <= j {
            while a[i as usize] < pivot {
                i += 1;
            }
            while a[j as usize] > pivot {
                j -= 1;
            }
            if i <= j {
                a.swap(i as usize, j as usize);
                i += 1;
                j -= 1;
            }
        }
        let (left, right) = a.split_at_mut(i as usize);
        let left = &mut left[..(j + 1) as usize];
        if left.len() < right.len() {
            quick_sort(left);
            a = right;
        } else {
            quick_sort(right);
            a = left;
        }
    }
    insertion_sort(a);
}

fn main() {
    let mut random = Random::new();
    let mut a: Vec<u32> = (0..COUNT).map(|_| random.next()).collect();
    quick_sort(&mut a);
    let checksum = a
        .iter()
        .fold(0u64, |sum, &value| sum.wrapping_mul(31).wrapping_add(value as u64));
    println!("{checksum}");
}
