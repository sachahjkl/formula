// Breadth-first search on a SIDE x SIDE grid where 30% of the cells are walls,
// from each of the four corners: a queue of cell numbers and an array of
// distances. The result is the count of the cells reached and the sum of
// their distances, over the four searches.

const SIDE: usize = 2048;
const CELLS: usize = SIDE * SIDE;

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
    let mut wall: Vec<bool> = (0..CELLS).map(|_| random.next() % 100 < 30).collect();
    let corners = [0, SIDE - 1, CELLS - SIDE, CELLS - 1];
    for &corner in &corners {
        wall[corner] = false;
    }
    let mut distance = vec![-1i32; CELLS];
    let mut queue = vec![0u32; CELLS];

    let mut reached = 0u64;
    let mut distances = 0u64;
    for &corner in &corners {
        distance.fill(-1);
        let mut head = 0;
        let mut tail = 0;
        distance[corner] = 0;
        queue[tail] = corner as u32;
        tail += 1;
        while head < tail {
            let cell = queue[head] as usize;
            head += 1;
            let x = cell % SIDE;
            let y = cell / SIDE;
            let next = distance[cell] + 1;
            reached += 1;
            distances += distance[cell] as u64;
            let mut neighbours = [0usize; 4];
            let mut count = 0;
            if y > 0 {
                neighbours[count] = cell - SIDE;
                count += 1;
            }
            if y < SIDE - 1 {
                neighbours[count] = cell + SIDE;
                count += 1;
            }
            if x > 0 {
                neighbours[count] = cell - 1;
                count += 1;
            }
            if x < SIDE - 1 {
                neighbours[count] = cell + 1;
                count += 1;
            }
            for &other in &neighbours[..count] {
                if !wall[other] && distance[other] < 0 {
                    distance[other] = next;
                    queue[tail] = other as u32;
                    tail += 1;
                }
            }
        }
    }
    println!("{} {}", reached, distances);
}
