// The spectral norm of the infinite matrix A(i, j) = 1 / ((i + j)(i + j + 1) / 2 + i + 1),
// cut to N x N: 10 steps of the power method on the product of A by its
// transpose, then sqrt(u.v / v.v).

const N: usize = 2000;

fn a(i: usize, j: usize) -> f64 {
    let sum = i + j;
    1.0 / ((sum * (sum + 1) / 2 + i + 1) as f64)
}

/// out = A in
fn times(input: &[f64], out: &mut [f64]) {
    for (i, o) in out.iter_mut().enumerate() {
        *o = input.iter().enumerate().map(|(j, x)| a(i, j) * x).sum();
    }
}

/// out = transpose(A) in
fn times_transposed(input: &[f64], out: &mut [f64]) {
    for (i, o) in out.iter_mut().enumerate() {
        *o = input.iter().enumerate().map(|(j, x)| a(j, i) * x).sum();
    }
}

fn times_both(input: &[f64], out: &mut [f64], work: &mut [f64]) {
    times(input, work);
    times_transposed(work, out);
}

fn main() {
    let mut u = vec![1.0; N];
    let mut v = vec![0.0; N];
    let mut work = vec![0.0; N];
    for _ in 0..10 {
        times_both(&u, &mut v, &mut work);
        times_both(&v, &mut u, &mut work);
    }
    let uv: f64 = u.iter().zip(&v).map(|(x, y)| x * y).sum();
    let vv: f64 = v.iter().map(|x| x * x).sum();
    println!("{:.12}", (uv / vv).sqrt());
}
