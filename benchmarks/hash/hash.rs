// A hash table with open addressing and linear probing: 2,000,000 random keys
// go into 4,194,304 slots, then 4,000,000 lookups (the same keys, then as
// many new keys). The checksum is the sum of the values found and the misses.

const KEYS: u64 = 2_000_000;
const SLOT_BITS: u32 = 22;
const SLOTS: usize = 1 << SLOT_BITS;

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

impl Random {
    fn key(&mut self) -> u64 {
        let high = self.next() as u64;
        let low = self.next() as u64;
        (high << 32 | low) | 1
    }
}

/// A key of 0 marks an empty slot.
struct Table {
    keys: Vec<u64>,
    values: Vec<u64>,
}

/// Fibonacci hashing: the high bits of the product with 2^64 / golden ratio.
fn slot_of(key: u64) -> usize {
    (key.wrapping_mul(0x9E3779B97F4A7C15) >> (64 - SLOT_BITS)) as usize
}

impl Table {
    fn new() -> Self {
        Table { keys: vec![0; SLOTS], values: vec![0; SLOTS] }
    }

    fn insert(&mut self, key: u64, value: u64) {
        let mut slot = slot_of(key);
        loop {
            let k = self.keys[slot];
            if k == 0 {
                self.keys[slot] = key;
                self.values[slot] = value;
                return;
            }
            if k == key {
                self.values[slot] += value;
                return;
            }
            slot = (slot + 1) & (SLOTS - 1);
        }
    }

    fn find(&self, key: u64) -> Option<u64> {
        let mut slot = slot_of(key);
        loop {
            let k = self.keys[slot];
            if k == key {
                return Some(self.values[slot]);
            }
            if k == 0 {
                return None;
            }
            slot = (slot + 1) & (SLOTS - 1);
        }
    }
}

fn main() {
    let mut table = Table::new();
    let mut random = Random::new();
    for i in 0..KEYS {
        table.insert(random.key(), i + 1);
    }
    let mut random = Random::new();
    let mut sum = 0u64;
    let mut misses = 0u64;
    for _ in 0..2 * KEYS {
        match table.find(random.key()) {
            Some(value) => sum += value,
            None => misses += 1,
        }
    }
    println!("{}", sum + misses);
}
