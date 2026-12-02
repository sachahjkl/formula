// Counts the substrings of length k of LENGTH random bases (A, C, G, T) for
// each k of SIZES, in hash tables with string keys: FNV-1a over the bytes of
// the key, open addressing with linear probing, a key compared byte by byte.
// The result is the sum over k of the counts of different keys, the sum of
// the greatest counts, and the counts of two fixed keys.

const LENGTH: usize = 2_000_000;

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

/// An entry names its key by its start in the bases; a count of 0 marks an
/// empty slot.
#[derive(Clone, Copy, Default)]
struct Entry {
    start: u32,
    count: u32,
}

struct Table<'a> {
    entries: Vec<Entry>,
    mask: usize,
    k: usize,
    bases: &'a [u8],
}

fn hash_of(key: &[u8]) -> u64 {
    key.iter().fold(0xcbf29ce484222325, |hash, &b| (hash ^ b as u64).wrapping_mul(0x100000001b3))
}

impl<'a> Table<'a> {
    fn new(k: usize, bases: &'a [u8]) -> Self {
        // At least twice the slots of the keys that can exist.
        let keys = if k < 11 { 1 << (2 * k) } else { LENGTH };
        let slots = (2 * keys).next_power_of_two();
        Table { entries: vec![Entry::default(); slots], mask: slots - 1, k, bases }
    }

    fn slot_of(&self, key: &[u8]) -> usize {
        let mut slot = hash_of(key) as usize & self.mask;
        loop {
            let e = self.entries[slot];
            if e.count == 0 || &self.bases[e.start as usize..e.start as usize + self.k] == key {
                return slot;
            }
            slot = (slot + 1) & self.mask;
        }
    }
}

fn main() {
    let mut random = Random::new();
    let bases: Vec<u8> = (0..LENGTH).map(|_| b"ACGT"[(random.next() >> 30) as usize]).collect();

    let mut unique = 0u64;
    let mut greatest = 0u64;
    let mut found12 = 0u64;
    let mut found18 = 0u64;
    for k in [1, 2, 3, 4, 6, 12, 18] {
        let mut table = Table::new(k, &bases);
        let mut table_greatest = 0;
        for (start, key) in bases.windows(k).enumerate() {
            let slot = table.slot_of(key);
            let e = &mut table.entries[slot];
            if e.count == 0 {
                e.start = start as u32;
                unique += 1;
            }
            e.count += 1;
            table_greatest = table_greatest.max(e.count);
        }
        greatest += table_greatest as u64;
        if k == 12 {
            found12 = table.entries[table.slot_of(b"CGGGGCGCTCCT")].count as u64;
        }
        if k == 18 {
            found18 = table.entries[table.slot_of(b"GCGGGGCGCTCCTCTCTA")].count as u64;
        }
    }
    println!("{} {} {} {}", unique, greatest, found12, found18);
}
