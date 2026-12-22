type: Changed

**Reuse type inference for repeated generic calls.** The checker can use the same specialization for positional calls with matching argument types in one body. It still checks each argument value and each call's effects.
