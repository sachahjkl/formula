// LZ77 matching over SIZE bytes of generated text (words of a vocabulary of
// 4096): a hash of the next 4 bytes finds the last place with the same hash, in
// a window of 65,535 bytes; a match of 4 to 255 bytes gives a pair (distance,
// length), else the byte is a literal. The result is the count of literals,
// the count of matches and a checksum of the tokens.

const SIZE: usize = 32 << 20;
const VOCABULARY: u32 = 4096;
const WORD_MAX: u32 = 8;
const HASH_BITS: u32 = 16;
const WINDOW: usize = 65535;
const MATCH_MIN: usize = 4;
const MATCH_MAX: usize = 255;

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

fn hash_at(data: &[u8], at: usize) -> usize {
    let word = u32::from_le_bytes(data[at..at + 4].try_into().unwrap());
    (word.wrapping_mul(2654435761) >> (32 - HASH_BITS)) as usize
}

fn main() {
    let mut random = Random::new();
    let vocabulary: Vec<Vec<u8>> = (0..VOCABULARY)
        .map(|_| {
            let length = 2 + random.next() % (WORD_MAX - 1);
            (0..length).map(|_| b'a' + (random.next() % 26) as u8).collect()
        })
        .collect();
    let mut data = Vec::with_capacity(SIZE);
    while data.len() + WORD_MAX as usize + 1 <= SIZE {
        data.extend_from_slice(&vocabulary[(random.next() % VOCABULARY) as usize]);
        data.push(b' ');
    }
    let size = data.len();

    // The last place of each hash, plus 1: 0 marks no place.
    let mut head = vec![0u32; 1 << HASH_BITS];
    let mut literals = 0u64;
    let mut matches = 0u64;
    let mut checksum = 0u64;
    let mut i = 0;
    while i + MATCH_MIN <= size {
        let h = hash_at(&data, i);
        let candidate = head[h] as usize;
        head[h] = (i + 1) as u32;
        let mut length = 0;
        if candidate != 0 && i - (candidate - 1) <= WINDOW {
            let limit = (size - i).min(MATCH_MAX);
            let before = &data[candidate - 1..candidate - 1 + limit];
            let here = &data[i..i + limit];
            length = before.iter().zip(here).take_while(|(x, y)| x == y).count();
        }
        if length >= MATCH_MIN {
            let distance = i - (candidate - 1);
            matches += 1;
            checksum = checksum.wrapping_mul(31).wrapping_add((distance << 8 | length) as u64);
            let mut j = i + 1;
            while j < i + length && j + MATCH_MIN <= size {
                head[hash_at(&data, j)] = (j + 1) as u32;
                j += 1;
            }
            i += length;
        } else {
            literals += 1;
            checksum = checksum.wrapping_mul(31).wrapping_add(data[i] as u64);
            i += 1;
        }
    }
    for &byte in &data[i..] {
        literals += 1;
        checksum = checksum.wrapping_mul(31).wrapping_add(byte as u64);
    }
    println!("{} {} {}", literals, matches, checksum);
}
