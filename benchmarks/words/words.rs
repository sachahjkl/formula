// A tokenizer and a string search over SIZE bytes of generated text: words
// of 1 to 10 lowercase letters from a vocabulary of 1024, between spaces and
// newlines. One pass counts the lines and the words and sums the FNV-1a hash
// of each word; a second pass counts the places of a pattern. The result is
// the four counts.

const SIZE: usize = 32 << 20;
const VOCABULARY: u32 = 1024;
const WORD_MAX: u32 = 10;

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

fn main() {
    let mut random = Random::new();
    let vocabulary: Vec<Vec<u8>> = (0..VOCABULARY)
        .map(|_| {
            let length = 1 + random.next() % WORD_MAX;
            (0..length).map(|_| b'a' + (random.next() % 26) as u8).collect()
        })
        .collect();
    let mut text = Vec::with_capacity(SIZE);
    while text.len() + WORD_MAX as usize + 1 <= SIZE {
        let word = &vocabulary[(random.next() % VOCABULARY) as usize];
        text.extend_from_slice(word);
        text.push(if random.next() % 12 == 0 { b'\n' } else { b' ' });
    }

    let mut lines = 0u64;
    let mut words = 0u64;
    let mut hashes = 0u64;
    let mut hash = 0u64;
    let mut in_word = false;
    for &c in &text {
        if c.is_ascii_lowercase() {
            if !in_word {
                words += 1;
                hash = 0xcbf29ce484222325;
                in_word = true;
            }
            hash = (hash ^ c as u64).wrapping_mul(0x100000001b3);
        } else {
            if in_word {
                hashes = hashes.wrapping_add(hash);
                in_word = false;
            }
            if c == b'\n' {
                lines += 1;
            }
        }
    }
    if in_word {
        hashes = hashes.wrapping_add(hash);
    }

    let pattern = b"es t";
    let found = text
        .windows(pattern.len())
        .filter(|window| window[0] == pattern[0] && window[1..] == pattern[1..])
        .count();
    println!("{} {} {} {}", lines, words, hashes, found);
}
