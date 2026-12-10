type: Changed

**A local constant follows the rule of a module constant**: a call in its value needs `#run`, and it reads no variable, as each one is an error at its place; a local constant ran such a call and read the first value of a variable of the file before.
