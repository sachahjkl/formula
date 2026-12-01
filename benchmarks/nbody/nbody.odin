// The n-body simulation of the Computer Language Benchmarks Game: the Sun and
// the four giant planets, 5,000,000 steps of 0.01, then the energy.
package nbody

import "core:fmt"
import "core:math"

STEPS :: 5_000_000
PI :: 3.141592653589793
SOLAR_MASS :: 4 * PI * PI
DAYS_PER_YEAR :: 365.24

Body :: struct {
	x, y, z, vx, vy, vz, mass: f64,
}

advance :: proc(bodies: []Body, dt: f64) {
	#no_bounds_check {
		for i in 0..<len(bodies) {
			for j in i + 1..<len(bodies) {
				dx := bodies[i].x - bodies[j].x
				dy := bodies[i].y - bodies[j].y
				dz := bodies[i].z - bodies[j].z
				distance_squared := dx * dx + dy * dy + dz * dz
				distance := math.sqrt(distance_squared)
				magnitude := dt / (distance_squared * distance)
				mass_i := bodies[i].mass * magnitude
				mass_j := bodies[j].mass * magnitude
				bodies[i].vx -= dx * mass_j
				bodies[i].vy -= dy * mass_j
				bodies[i].vz -= dz * mass_j
				bodies[j].vx += dx * mass_i
				bodies[j].vy += dy * mass_i
				bodies[j].vz += dz * mass_i
			}
		}
		for i in 0..<len(bodies) {
			b := &bodies[i]
			b.x += dt * b.vx
			b.y += dt * b.vy
			b.z += dt * b.vz
		}
	}
}

energy :: proc(bodies: []Body) -> f64 {
	e := 0.0
	for i in 0..<len(bodies) {
		b := bodies[i]
		e += 0.5 * b.mass * (b.vx * b.vx + b.vy * b.vy + b.vz * b.vz)
		for j in i + 1..<len(bodies) {
			dx := b.x - bodies[j].x
			dy := b.y - bodies[j].y
			dz := b.z - bodies[j].z
			e -= b.mass * bodies[j].mass / math.sqrt(dx * dx + dy * dy + dz * dz)
		}
	}
	return e
}

offset_momentum :: proc(bodies: []Body) {
	px, py, pz: f64
	for i in 0..<len(bodies) {
		px += bodies[i].vx * bodies[i].mass
		py += bodies[i].vy * bodies[i].mass
		pz += bodies[i].vz * bodies[i].mass
	}
	bodies[0].vx = -px / SOLAR_MASS
	bodies[0].vy = -py / SOLAR_MASS
	bodies[0].vz = -pz / SOLAR_MASS
}

main :: proc() {
	bodies := [5]Body{
		// The Sun
		{0, 0, 0, 0, 0, 0, SOLAR_MASS},
		// Jupiter
		{
			4.84143144246472090e+00, -1.16032004402742839e+00, -1.03622044471123109e-01,
			1.66007664274403694e-03 * DAYS_PER_YEAR, 7.69901118419740425e-03 * DAYS_PER_YEAR, -6.90460016972063023e-05 * DAYS_PER_YEAR,
			9.54791938424326609e-04 * SOLAR_MASS,
		},
		// Saturn
		{
			8.34336671824457987e+00, 4.12479856412430479e+00, -4.03523417114321381e-01,
			-2.76742510726862411e-03 * DAYS_PER_YEAR, 4.99852801234917238e-03 * DAYS_PER_YEAR, 2.30417297573763929e-05 * DAYS_PER_YEAR,
			2.85885980666130812e-04 * SOLAR_MASS,
		},
		// Uranus
		{
			1.28943695621391310e+01, -1.51111514016986312e+01, -2.23307578892655734e-01,
			2.96460137564761618e-03 * DAYS_PER_YEAR, 2.37847173959480950e-03 * DAYS_PER_YEAR, -2.96589568540237556e-05 * DAYS_PER_YEAR,
			4.36624404335156298e-05 * SOLAR_MASS,
		},
		// Neptune
		{
			1.53796971148509165e+01, -2.59193146099879641e+01, 1.79258772950371181e-01,
			2.68067772490389322e-03 * DAYS_PER_YEAR, 1.62824170038242295e-03 * DAYS_PER_YEAR, -9.51592254519715870e-05 * DAYS_PER_YEAR,
			5.15138902046611451e-05 * SOLAR_MASS,
		},
	}
	offset_momentum(bodies[:])
	for _ in 0..<STEPS do advance(bodies[:], 0.01)
	fmt.printf("%.12f\n", energy(bodies[:]))
}
