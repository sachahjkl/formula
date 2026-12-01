// The n-body simulation of the Computer Language Benchmarks Game: the Sun and
// the four giant planets, 5,000,000 steps of 0.01, then the energy.

const STEPS: usize = 5_000_000;
const PI: f64 = 3.141592653589793;
const SOLAR_MASS: f64 = 4.0 * PI * PI;
const DAYS_PER_YEAR: f64 = 365.24;

#[derive(Clone, Copy)]
struct Body {
    x: f64,
    y: f64,
    z: f64,
    vx: f64,
    vy: f64,
    vz: f64,
    mass: f64,
}

fn advance(bodies: &mut [Body; 5], dt: f64) {
    for i in 0..bodies.len() {
        let (left, right) = bodies.split_at_mut(i + 1);
        let a = &mut left[i];
        for b in right.iter_mut() {
            let dx = a.x - b.x;
            let dy = a.y - b.y;
            let dz = a.z - b.z;
            let distance_squared = dx * dx + dy * dy + dz * dz;
            let distance = distance_squared.sqrt();
            let magnitude = dt / (distance_squared * distance);
            let mass_a = a.mass * magnitude;
            let mass_b = b.mass * magnitude;
            a.vx -= dx * mass_b;
            a.vy -= dy * mass_b;
            a.vz -= dz * mass_b;
            b.vx += dx * mass_a;
            b.vy += dy * mass_a;
            b.vz += dz * mass_a;
        }
    }
    for b in bodies.iter_mut() {
        b.x += dt * b.vx;
        b.y += dt * b.vy;
        b.z += dt * b.vz;
    }
}

fn energy(bodies: &[Body; 5]) -> f64 {
    let mut e = 0.0;
    for (i, a) in bodies.iter().enumerate() {
        e += 0.5 * a.mass * (a.vx * a.vx + a.vy * a.vy + a.vz * a.vz);
        for b in &bodies[i + 1..] {
            let dx = a.x - b.x;
            let dy = a.y - b.y;
            let dz = a.z - b.z;
            e -= a.mass * b.mass / (dx * dx + dy * dy + dz * dz).sqrt();
        }
    }
    e
}

fn offset_momentum(bodies: &mut [Body; 5]) {
    let (mut px, mut py, mut pz) = (0.0, 0.0, 0.0);
    for b in bodies.iter() {
        px += b.vx * b.mass;
        py += b.vy * b.mass;
        pz += b.vz * b.mass;
    }
    bodies[0].vx = -px / SOLAR_MASS;
    bodies[0].vy = -py / SOLAR_MASS;
    bodies[0].vz = -pz / SOLAR_MASS;
}

fn body(position: [f64; 3], velocity: [f64; 3], mass: f64) -> Body {
    Body {
        x: position[0],
        y: position[1],
        z: position[2],
        vx: velocity[0] * DAYS_PER_YEAR,
        vy: velocity[1] * DAYS_PER_YEAR,
        vz: velocity[2] * DAYS_PER_YEAR,
        mass: mass * SOLAR_MASS,
    }
}

fn main() {
    let mut bodies = [
        // The Sun
        body([0.0; 3], [0.0; 3], 1.0),
        // Jupiter
        body(
            [4.84143144246472090e+00, -1.16032004402742839e+00, -1.03622044471123109e-01],
            [1.66007664274403694e-03, 7.69901118419740425e-03, -6.90460016972063023e-05],
            9.54791938424326609e-04,
        ),
        // Saturn
        body(
            [8.34336671824457987e+00, 4.12479856412430479e+00, -4.03523417114321381e-01],
            [-2.76742510726862411e-03, 4.99852801234917238e-03, 2.30417297573763929e-05],
            2.85885980666130812e-04,
        ),
        // Uranus
        body(
            [1.28943695621391310e+01, -1.51111514016986312e+01, -2.23307578892655734e-01],
            [2.96460137564761618e-03, 2.37847173959480950e-03, -2.96589568540237556e-05],
            4.36624404335156298e-05,
        ),
        // Neptune
        body(
            [1.53796971148509165e+01, -2.59193146099879641e+01, 1.79258772950371181e-01],
            [2.68067772490389322e-03, 1.62824170038242295e-03, -9.51592254519715870e-05],
            5.15138902046611451e-05,
        ),
    ];
    offset_momentum(&mut bodies);
    for _ in 0..STEPS {
        advance(&mut bodies, 0.01);
    }
    println!("{:.12}", energy(&bodies));
}
