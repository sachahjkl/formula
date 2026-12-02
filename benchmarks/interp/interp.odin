// An interpreter of a small register machine: a loop that reads one
// instruction and switches on its operation. The program sums the lengths of
// the Collatz sequences of the numbers from 1 to LIMIT.
package interp

import "core:fmt"

LIMIT :: 300_000

Operation :: enum u8 {
	Halt,
	Load,         // r[a] = value
	Add,          // r[a] = r[b] + value
	Multiply,     // r[a] = r[b] * value
	And,          // r[a] = r[b] & value
	Shift_Right,  // r[a] = r[b] >> value
	Jump,         // pc = value
	Jump_If_Zero, // if r[a] == 0, pc = value
	Jump_If_One,  // if r[a] == 1, pc = value
	Jump_If_Less, // if r[a] < r[b], pc = value
}

Instruction :: struct {
	operation: Operation,
	a, b:      u8,
	value:     i32,
}

PROGRAM := [?]Instruction{
	{.Load, 0, 0, 1},            //  0: n = 1
	{.Load, 2, 0, 0},            //  1: total = 0
	{.Load, 3, 0, LIMIT + 1},    //  2: end
	{.Add, 1, 0, 0},             //  3: x = n
	{.Jump_If_One, 1, 0, 13},    //  4: while x != 1
	{.And, 4, 1, 1},             //  5:   odd = x & 1
	{.Jump_If_Zero, 4, 0, 10},   //  6:   if odd
	{.Multiply, 1, 1, 3},        //  7:     x = 3 x + 1
	{.Add, 1, 1, 1},             //  8:
	{.Jump, 0, 0, 11},           //  9:   else
	{.Shift_Right, 1, 1, 1},     // 10:     x = x / 2
	{.Add, 2, 2, 1},             // 11:   total += 1
	{.Jump, 0, 0, 4},            // 12:
	{.Add, 0, 0, 1},             // 13: n += 1
	{.Jump_If_Less, 0, 3, 3},    // 14: while n < end
	{.Halt, 0, 0, 0},            // 15
}

run :: proc(code: []Instruction) -> i64 {
	r: [8]i64
	pc := 0
	#no_bounds_check for {
		i := code[pc]
		pc += 1
		switch i.operation {
		case .Halt:
			return r[2]
		case .Load:
			r[i.a] = i64(i.value)
		case .Add:
			r[i.a] = r[i.b] + i64(i.value)
		case .Multiply:
			r[i.a] = r[i.b] * i64(i.value)
		case .And:
			r[i.a] = r[i.b] & i64(i.value)
		case .Shift_Right:
			r[i.a] = r[i.b] >> uint(i.value)
		case .Jump:
			pc = int(i.value)
		case .Jump_If_Zero:
			if r[i.a] == 0 do pc = int(i.value)
		case .Jump_If_One:
			if r[i.a] == 1 do pc = int(i.value)
		case .Jump_If_Less:
			if r[i.a] < r[i.b] do pc = int(i.value)
		}
	}
}

main :: proc() {
	fmt.println(run(PROGRAM[:]))
}
