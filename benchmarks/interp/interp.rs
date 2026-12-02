// An interpreter of a small register machine: a loop that reads one
// instruction and switches on its operation. The program sums the lengths of
// the Collatz sequences of the numbers from 1 to LIMIT.

const LIMIT: i32 = 300_000;

#[derive(Clone, Copy)]
#[repr(u8)]
enum Operation {
    Halt,
    Load,       // r[a] = value
    Add,        // r[a] = r[b] + value
    Multiply,   // r[a] = r[b] * value
    And,        // r[a] = r[b] & value
    ShiftRight, // r[a] = r[b] >> value
    Jump,       // pc = value
    JumpIfZero, // if r[a] == 0, pc = value
    JumpIfOne,  // if r[a] == 1, pc = value
    JumpIfLess, // if r[a] < r[b], pc = value
}

#[derive(Clone, Copy)]
struct Instruction {
    operation: Operation,
    a: u8,
    b: u8,
    value: i32,
}

const fn i(operation: Operation, a: u8, b: u8, value: i32) -> Instruction {
    Instruction { operation, a, b, value }
}

use Operation::*;

const PROGRAM: [Instruction; 16] = [
    i(Load, 0, 0, 1),           //  0: n = 1
    i(Load, 2, 0, 0),           //  1: total = 0
    i(Load, 3, 0, LIMIT + 1),   //  2: end
    i(Add, 1, 0, 0),            //  3: x = n
    i(JumpIfOne, 1, 0, 13),     //  4: while x != 1
    i(And, 4, 1, 1),            //  5:   odd = x & 1
    i(JumpIfZero, 4, 0, 10),    //  6:   if odd
    i(Multiply, 1, 1, 3),       //  7:     x = 3 x + 1
    i(Add, 1, 1, 1),            //  8:
    i(Jump, 0, 0, 11),          //  9:   else
    i(ShiftRight, 1, 1, 1),     // 10:     x = x / 2
    i(Add, 2, 2, 1),            // 11:   total += 1
    i(Jump, 0, 0, 4),           // 12:
    i(Add, 0, 0, 1),            // 13: n += 1
    i(JumpIfLess, 0, 3, 3),     // 14: while n < end
    i(Halt, 0, 0, 0),           // 15
];

fn run(code: &[Instruction]) -> i64 {
    let mut r = [0i64; 8];
    let mut pc = 0;
    loop {
        let i = code[pc];
        pc += 1;
        let (a, b, value) = (i.a as usize, i.b as usize, i.value as i64);
        match i.operation {
            Halt => return r[2],
            Load => r[a] = value,
            Add => r[a] = r[b].wrapping_add(value),
            Multiply => r[a] = r[b].wrapping_mul(value),
            And => r[a] = r[b] & value,
            ShiftRight => r[a] = r[b] >> value,
            Jump => pc = value as usize,
            JumpIfZero => {
                if r[a] == 0 {
                    pc = value as usize
                }
            }
            JumpIfOne => {
                if r[a] == 1 {
                    pc = value as usize
                }
            }
            JumpIfLess => {
                if r[a] < r[b] {
                    pc = value as usize
                }
            }
        }
    }
}

fn main() {
    println!("{}", run(&PROGRAM));
}
