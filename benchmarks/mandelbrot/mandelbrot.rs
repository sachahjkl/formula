// The Mandelbrot set on a SIZE x SIZE grid over [-1.5, 0.5] x [-1, 1]: a
// point is in the set when |z| stays at most 2 for 50 steps of z = z * z + c.
// Each row packs 8 points in a byte, the first one in the high bit. The result
// is a checksum of the bytes.

const SIZE: usize = 1600;
const STEPS: usize = 50;

fn inside(cr: f64, ci: f64) -> bool {
    let mut zr = 0.0;
    let mut zi = 0.0;
    for _ in 0..STEPS {
        let zr2 = zr * zr;
        let zi2 = zi * zi;
        if zr2 + zi2 > 4.0 {
            return false;
        }
        zi = 2.0 * zr * zi + ci;
        zr = zr2 - zi2 + cr;
    }
    true
}

fn main() {
    let mut checksum = 0u64;
    for y in 0..SIZE {
        let ci = 2.0 * y as f64 / SIZE as f64 - 1.0;
        for x in (0..SIZE).step_by(8) {
            let mut bits = 0u8;
            for bit in 0..8 {
                let cr = 2.0 * (x + bit) as f64 / SIZE as f64 - 1.5;
                bits = bits << 1 | inside(cr, ci) as u8;
            }
            checksum = checksum.wrapping_mul(31).wrapping_add(bits as u64);
        }
    }
    println!("{}", checksum);
}
