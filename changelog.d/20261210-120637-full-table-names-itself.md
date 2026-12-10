type: Changed

**A program that fills a table of the compiler stops with a message that names the table**: a program with more than 524,288 types, 524,288 symbols, 1,048,576 fields or 2,097,152 locals stopped with an internal error of a bounds check; it now stops with "the program has more than 524288 types, the most that the compiler holds".
